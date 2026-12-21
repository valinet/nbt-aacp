package org.nbtaacp.companion;

import com.jcraft.jsch.ChannelExec;
import com.jcraft.jsch.HostKey;
import com.jcraft.jsch.HostKeyRepository;
import com.jcraft.jsch.JSch;
import com.jcraft.jsch.JSchException;
import com.jcraft.jsch.Session;
import com.jcraft.jsch.SocketFactory;
import com.jcraft.jsch.UserInfo;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.InterruptedIOException;
import java.io.OutputStream;
import java.net.Socket;
import java.nio.ByteBuffer;
import java.nio.CharBuffer;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.Base64;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.ScheduledFuture;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicBoolean;

final class SshExec implements Exec {
    private static final int MAX_OUTPUT = 32 << 20;
    private static final ScheduledExecutorService DEADLINES = Executors.newSingleThreadScheduledExecutor(action -> {
        Thread thread = new Thread(action, "ssh-deadline");
        thread.setDaemon(true);
        return thread;
    });

    private final Session session;
    private final Socket socket;

    final String fingerprint;

    private SshExec(Session session, Socket socket, String fingerprint) {
        this.fingerprint=fingerprint;
        this.session = session;
        this.socket = socket;
    }

    static SshExec connect(Socket socket, String host, int port, char[] password, CompanionApi.PinStore store,
            CompanionApi.TrustPrompt confirm, Operation op) throws IOException {
        Session session = null;
        boolean connected = false;
        try {
            op.attach(() -> UsbLink.closeQuietly(socket));
            PinRepository pins = new PinRepository(host, port, store, confirm, op);
            session = new JSch().getSession("root", host, port);
            session.setHostKeyRepository(pins);
            session.setSocketFactory(new ExistingSocket(socket));
            session.setConfig("server_host_key", "ssh-rsa");
            session.setConfig("kex", session.getConfig("kex") + ",diffie-hellman-group14-sha1,diffie-hellman-group-exchange-sha1");
            session.setConfig("NumberOfPasswordPrompts", "1");
            session.setConfig("StrictHostKeyChecking", "yes");
            session.setConfig("PreferredAuthentications", "password,keyboard-interactive");
            session.setDaemonThread(true);
            session.setServerAliveInterval(15000);
            session.setServerAliveCountMax(3);
            ByteBuffer encoded = StandardCharsets.UTF_8.encode(CharBuffer.wrap(password));
            byte[] utf8 = new byte[encoded.remaining()];
            encoded.get(utf8);
            if (encoded.hasArray()) Arrays.fill(encoded.array(), (byte) 0);
            try {
                session.setPassword(utf8);
                session.connect(60000);
                op.check();
            } catch (JSchException e) {
                op.check();
                if (pins.failure != null) throw pins.failure;
                String message = e.getMessage();
                if (message != null && (message.startsWith("Auth fail") || message.startsWith("Auth cancel"))) {
                    throw new InstallException("Login failed: wrong user or password.", e);
                }
                if (!pins.seen && (e.getCause() instanceof IOException || !socket.isConnected())) {
                    throw new Unavailable(e);
                }
                throw new InstallException("SSH error: " + message, e);
            } finally {
                Arrays.fill(utf8, (byte) 0);
                session.setPassword((byte[]) null);
            }
            op.log("SSH root@" + host + ":" + port + "  host key ssh-rsa " + pins.fingerprint);
            op.check();
            SshExec result = new SshExec(session, socket, pins.fingerprint);
            connected = true;
            return result;
        } catch (JSchException e) {
            throw new InstallException("SSH error: " + e.getMessage(), e);
        } finally {
            op.detach();
            if (!connected) {
                UsbLink.closeQuietly(socket);
                if (session != null) session.disconnect();
            }
        }
    }

    static final class Unavailable extends IOException {
        private static final long serialVersionUID = 1L;

        Unavailable(Throwable cause) { super("The SSH stream ended before the head unit was identified.", cause); }
    }

    @Override
    public Result execute(String command, byte[] stdin, int timeoutSeconds, Operation op) throws IOException {
        if (!session.isConnected()) throw new InstallException("SSH disconnected. Connect to the head unit again.");
        AtomicBoolean timedOut = new AtomicBoolean();
        ScheduledFuture<?> deadline = DEADLINES.schedule(() -> {
            timedOut.set(true);
            UsbLink.closeQuietly(socket);
        }, timeoutSeconds, TimeUnit.SECONDS);
        ChannelExec channel = null;
        BoundedOutput stdout = new BoundedOutput();
        BoundedOutput stderr = new BoundedOutput();
        try {
            op.attach(() -> UsbLink.closeQuietly(socket));
            channel = (ChannelExec) session.openChannel("exec");
            channel.setCommand(command);
            channel.setOutputStream(stdout, true);
            channel.setErrStream(stderr, true);
            try (OutputStream out = channel.getOutputStream()) {
                channel.connect(20000);
                for (int offset = 0; offset < stdin.length; offset += 32768) {
                    op.check();
                    out.write(stdin, offset, Math.min(32768, stdin.length - offset));
                }
            }
            while (!channel.isClosed() && session.isConnected() && !(channel.isEOF() && channel.getExitStatus() != -1)) {
                op.check();
                if (timedOut.get()) throw new InstallException("Timeout: " + command);
                try {
                    Thread.sleep(20);
                } catch (InterruptedException e) {
                    Thread.currentThread().interrupt();
                    throw new InterruptedIOException("Cancelled.");
                }
            }
            op.check();
            if (timedOut.get()) throw new InstallException("Timeout: " + command);
            if (stdout.exceeded() || stderr.exceeded()) throw new InstallException("SSH output exceeds the size limit.");
            return new Result(channel.getExitStatus(), stdout.bytes(), stderr.bytes());
        } catch (JSchException | IOException e) {
            op.check();
            if (timedOut.get()) throw new InstallException("Timeout: " + command, e);
            if (e instanceof InstallException) throw (InstallException) e;
            throw new InstallException("SSH command failed: " + command, e);
        } finally {
            deadline.cancel(false);
            op.detach();
            if (channel != null) channel.disconnect();
        }
    }

    boolean connected() { return session.isConnected() && !socket.isClosed(); }

    @Override
    public void close() {
        UsbLink.closeQuietly(socket);
        session.disconnect();
    }

    private static final class ExistingSocket implements SocketFactory {
        private final Socket socket;

        ExistingSocket(Socket socket) { this.socket = socket; }

        @Override public Socket createSocket(String host, int port) { return socket; }
        @Override public InputStream getInputStream(Socket value) throws IOException { return value.getInputStream(); }
        @Override public OutputStream getOutputStream(Socket value) throws IOException { return value.getOutputStream(); }
    }

    private static final class BoundedOutput extends OutputStream {
        private final ByteArrayOutputStream data = new ByteArrayOutputStream();
        private boolean exceeded;

        @Override
        public synchronized void write(int value) {
            if (data.size() == MAX_OUTPUT) exceeded = true;
            else data.write(value);
        }

        @Override
        public synchronized void write(byte[] bytes, int offset, int length) {
            if (length > MAX_OUTPUT - data.size()) exceeded = true;
            if (!exceeded) data.write(bytes, offset, length);
        }

        synchronized boolean exceeded() { return exceeded; }
        synchronized byte[] bytes() { return data.toByteArray(); }
    }

    static final class PinRepository implements HostKeyRepository {
        private final String host;
        private final int port;
        private final String id;
        private final CompanionApi.PinStore store;
        private final CompanionApi.TrustPrompt confirm;
        private final Operation op;
        private IOException failure;
        private String fingerprint;
        private boolean seen;

        PinRepository(String host, int port, CompanionApi.PinStore store, CompanionApi.TrustPrompt confirm, Operation op) {
            this.host = host;
            this.port = port;
            this.id = "[" + host + "]:" + port;
            this.store = store;
            this.confirm = confirm;
            this.op = op;
        }

        @Override
        public int check(String ignored, byte[] key) {
            // Called during key exchange, before password authentication.
            seen = true;
            fingerprint = "SHA256:" + Base64.getEncoder().withoutPadding()
                    .encodeToString(ReleaseZip.sha256().digest(key));
            try {
                op.check();
                String pinned = store.load(id);
                if (pinned == null) {
                    if (!confirm.accept(host, port, fingerprint)) throw new InstallException("SSH host key was not trusted.");
                    op.check();
                    pinned = store.pinIfAbsent(id, fingerprint);
                    if (pinned == null) throw new InstallException("SSH host key pin was not saved.");
                }
                if (!fingerprint.equals(pinned)) {
                    throw new InstallException("SSH host key changed for " + id + ". Expected " + pinned +
                            ", received " + fingerprint + ". Connection refused.");
                }
                return OK;
            } catch (IOException e) {
                failure = e;
                return CHANGED;
            }
        }

        @Override public void add(HostKey key, UserInfo user) {}
        @Override public void remove(String ignored, String type) {}
        @Override public void remove(String ignored, String type, byte[] key) {}
        @Override public String getKnownHostsRepositoryID() { return id; }
        @Override public HostKey[] getHostKey() { return new HostKey[0]; }
        @Override public HostKey[] getHostKey(String ignored, String type) { return new HostKey[0]; }
    }
}
