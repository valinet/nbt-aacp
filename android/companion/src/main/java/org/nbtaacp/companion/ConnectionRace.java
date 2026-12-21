package org.nbtaacp.companion;

import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import javax.net.SocketFactory;

/** First authenticated session wins. Close all competing sockets, even if they finish late. */
final class ConnectionRace {
    private final List<Operation> attempts = new ArrayList<>();
    private final CountDownLatch finished = new CountDownLatch(1);
    private int pending;
    private boolean stopped;
    private IOException failure;
    SshExec session;
    String route;

    ConnectionRace(UsbLink usb, String host, int port, char[] password, CompanionApi.PinStore pins,
                   CompanionApi.TrustPrompt trust, java.util.Map<String, SocketFactory> routes,
                   Operation parent) throws IOException {
        pending = routes.size() + (usb == null ? 0 : 1);
        if (pending == 0) throw new IOException("No network available.");
        try {
            parent.attach(finished::countDown);
            if (usb != null) start("USB", usb, null, host, port, password, pins, trust);
            routes.forEach((name, factory) -> start(name, null, factory, host, port, password, pins, trust));
            finished.await(15, TimeUnit.SECONDS);
            parent.check();
            synchronized (this) {
                stopped = true;
                if (session == null) throw failure != null ? failure : new IOException("Connection timed out.");
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
            throw new IOException("Connection interrupted.", e);
        } finally {
            synchronized (this) {
                if (!stopped) UsbLink.closeQuietly(session);
                stopped = true;
            }
            attempts.forEach(Operation::cancel);
            parent.detach();
        }
    }

    private void start(String name, UsbLink usb, SocketFactory factory, String host, int port, char[] password,
                       CompanionApi.PinStore pins, CompanionApi.TrustPrompt trust) {
        Operation op = new Operation(ignored -> {});
        attempts.add(op);
        char[] copy = password.clone();
        Thread thread = new Thread(() -> {
            Socket socket = null;
            try {
                if (usb != null) socket = usb.claim(8000, op);
                else {
                    socket = factory.createSocket();
                    Socket connecting = socket;
                    op.attach(() -> UsbLink.closeQuietly(connecting));
                    socket.connect(new InetSocketAddress(host, port), 5000);
                }
                SshExec candidate = SshExec.connect(socket, host, port, copy, pins, trust, op);
                synchronized (this) {
                    if (stopped || session != null) candidate.close();
                    else {
                        session = candidate;
                        route = name;
                        socket = null;
                        finished.countDown();
                    }
                }
            } catch (IOException | RuntimeException e) {
                synchronized (this) {
                    if (failure == null || e instanceof InstallException) {
                        failure = e instanceof IOException ? (IOException)e : new IOException(e);
                    }
                    if (--pending == 0) finished.countDown();
                }
            } finally {
                Arrays.fill(copy, '\0');
                UsbLink.closeQuietly(socket);
            }
        }, "connect-" + name);
        thread.setDaemon(true);
        thread.start();
    }
}
