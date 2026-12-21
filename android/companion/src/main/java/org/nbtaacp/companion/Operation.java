package org.nbtaacp.companion;

import java.io.InterruptedIOException;
import java.util.function.Consumer;

final class Operation {
    private final Consumer<String> progress;
    private Runnable abort;
    private boolean cancelled;

    Operation(Consumer<String> progress) { this.progress = progress; }

    void log(String message) { progress.accept(message); }

    synchronized void check() throws InterruptedIOException {
        if (cancelled || Thread.currentThread().isInterrupted()) throw new InterruptedIOException("Cancelled.");
    }

    synchronized void attach(Runnable action) throws InterruptedIOException {
        check();
        abort = action;
    }

    synchronized void detach() { abort = null; }

    private boolean committed;

    synchronized void commit() throws InterruptedIOException {
        check();
        committed = true;
        log("commit");
    }

    void cancel() {
        Runnable action;
        synchronized (this) {
            if (committed) return;
            cancelled = true;
            action = abort;
            abort = null;
        }
        if (action != null) action.run();
    }
}
