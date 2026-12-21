package org.nbtaacp.companion;

import java.io.IOException;
import java.io.InputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.net.SocketTimeoutException;
import java.util.ArrayDeque;
import java.util.Deque;
import java.util.HashSet;
import java.util.Iterator;
import java.util.Set;
import java.util.concurrent.TimeUnit;

final class UsbLink implements AutoCloseable {
    static final int PORT = 47622;
    private static final int MAX_IDLE = 2;
    private static final long RECONNECT_MS = 15_000;
    private static final String GREETING = "USBLINK1 ";
    /** Builds that carry Kern's helper (e.g. the Refined fork) greet with KERNLINK1; the claim protocol is identical. */
    private static final String KERN_GREETING = "KERNLINK1 ";

    private final Object lock = new Object();
    private final Deque<Socket> idle = new ArrayDeque<>();
    private final Set<Socket> pending = new HashSet<>();
    private final ServerSocket server;
    private final Thread acceptor;
    private final Thread keeper;
    private boolean closed;
    private long lostAt;

    UsbLink(int port) throws IOException {
        server = new ServerSocket();
        try {
            server.setReuseAddress(true);
            server.bind(new InetSocketAddress(InetAddress.getByAddress(new byte[]{127, 0, 0, 1}), port), 4);
        } catch (IOException e) {
            server.close();
            throw e;
        }
        acceptor = start("usb-link", this::accept);
        keeper = start("usb-link-check", this::expire);
    }

    int port() { return server.getLocalPort(); }

    CompanionApi.UsbState state() {
        synchronized (lock) {
            if (closed) return CompanionApi.UsbState.OFF;
            if (!idle.isEmpty()) return CompanionApi.UsbState.READY;
            if (lostAt != 0 && System.nanoTime() - lostAt < TimeUnit.MILLISECONDS.toNanos(RECONNECT_MS)) {
                return CompanionApi.UsbState.RECONNECTING;
            }
            return CompanionApi.UsbState.LISTENING;
        }
    }

    Socket claim(long waitMs, Operation op) throws IOException {
        long end = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(waitMs);
        boolean unanswered = false;
        while (true) {
            Socket socket;
            synchronized (lock) {
                while (!closed && idle.isEmpty()) {
                    op.check();
                    long left = end - System.nanoTime();
                    if (left <= 0) throw new SocketTimeoutException(unanswered ?
                            "The USB link did not answer." : "No USB link to the head unit.");
                    try {
                        TimeUnit.NANOSECONDS.timedWait(lock, Math.min(left, TimeUnit.MILLISECONDS.toNanos(100)));
                    } catch (InterruptedException e) {
                        Thread.currentThread().interrupt();
                        op.check();
                    }
                }
                if (closed) throw new IOException("The USB link is off.");
                op.check();
                socket = idle.removeFirst();
                if (idle.isEmpty()) lostAt = System.nanoTime();
                pending.add(socket);
            }

            boolean claimed = false;
            try {
                op.attach(() -> closeQuietly(socket));
                socket.setSoTimeout(remaining(end, 4000));
                socket.getOutputStream().write(Installer.ascii("SSH\n"));
                socket.getOutputStream().flush();
                InputStream in = socket.getInputStream();
                for (int expected : new int[]{'O', 'K', '\n'}) {
                    socket.setSoTimeout(remaining(end, 4000));
                    if (in.read() != expected) throw new IOException("The USB link refused the claim.");
                }
                socket.setSoTimeout(0);
                op.check();
                synchronized (lock) {
                    if (closed) throw new IOException("The USB link is off.");
                    pending.remove(socket);
                    claimed = true;
                }
                return socket;
            } catch (IOException e) {
                op.check();
                unanswered = true;
                if (System.nanoTime() >= end) {
                    throw new SocketTimeoutException("The USB link did not answer.");
                }
            } finally {
                op.detach();
                if (!claimed) {
                    closeQuietly(socket);
                    synchronized (lock) { pending.remove(socket); }
                }
            }
        }
    }

    private void accept() {
        while (!server.isClosed()) {
            Socket socket;
            try {
                socket = server.accept();
            } catch (IOException e) {
                closeQuietly(server);
                return;
            }
            synchronized (lock) {
                if (closed) {
                    closeQuietly(socket);
                    return;
                }
                pending.add(socket);
            }
            boolean standby = false;
            try {
                socket.setTcpNoDelay(true);
                String line = greeting(socket);
                if (line == null || !(line.startsWith(GREETING) || line.startsWith(KERN_GREETING))) continue;
                synchronized (lock) {
                    if (closed) return;
                    pending.remove(socket);
                    idle.addLast(socket);
                    standby = true;
                    if (idle.size() > MAX_IDLE) closeQuietly(idle.removeFirst());
                    lock.notifyAll();
                }
            } catch (IOException ignored) {
                // A later standby stream may still arrive.
            } finally {
                if (!standby) {
                    closeQuietly(socket);
                    synchronized (lock) { pending.remove(socket); }
                }
            }
        }
    }

    private void expire() {
        while (!server.isClosed()) {
            try {
                Thread.sleep(3000);
            } catch (InterruptedException e) {
                return;
            }
            synchronized (lock) {
                boolean hadStandby = !idle.isEmpty();
                for (Iterator<Socket> it = idle.iterator(); it.hasNext(); ) {
                    Socket socket = it.next();
                    if (!alive(socket)) {
                        it.remove();
                        closeQuietly(socket);
                    }
                }
                if (hadStandby && idle.isEmpty()) lostAt = System.nanoTime();
            }
        }
    }

    private static String greeting(Socket socket) throws IOException {
        long end = System.nanoTime() + TimeUnit.SECONDS.toNanos(3);
        InputStream in = socket.getInputStream();
        StringBuilder line = new StringBuilder();
        while (line.length() < 64) {
            socket.setSoTimeout(remaining(end, 3000));
            int c = in.read();
            if (c == '\n') return line.toString();
            if (c < 0x20 || c > 0x7e) return null;
            line.append((char) c);
        }
        return null;
    }

    private static int remaining(long deadline, int maximum) throws SocketTimeoutException {
        long millis = TimeUnit.NANOSECONDS.toMillis(deadline - System.nanoTime());
        if (millis <= 0) throw new SocketTimeoutException();
        return (int) Math.min(millis, maximum);
    }

    private static boolean alive(Socket socket) {
        try {
            socket.setSoTimeout(1);
            socket.getInputStream().read();
            return false; // An idle stream has sent EOF or unexpected data.
        } catch (SocketTimeoutException quiet) {
            return true;
        } catch (IOException e) {
            return false;
        }
    }

    private static Thread start(String name, Runnable action) {
        Thread thread = new Thread(action, name);
        thread.setDaemon(true);
        thread.start();
        return thread;
    }

    static void closeQuietly(AutoCloseable resource) {
        if (resource == null) return;
        try {
            resource.close();
        } catch (Exception ignored) {
            // The resource is already ending.
        }
    }

    @Override
    public void close() {
        synchronized (lock) {
            closed = true;
            closeQuietly(server);
            for (Socket socket : idle) closeQuietly(socket);
            for (Socket socket : pending) closeQuietly(socket);
            idle.clear();
            pending.clear();
            lock.notifyAll();
        }
        acceptor.interrupt();
        keeper.interrupt();
    }
}
