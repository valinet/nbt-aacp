package org.nbtaacp.companion;

import java.io.IOException;
import java.nio.charset.StandardCharsets;

interface Exec extends AutoCloseable {
    byte[] EMPTY = new byte[0];

    final class Result {
        final int code;
        final byte[] out;
        final byte[] err;

        Result(int code, byte[] out, byte[] err) {
            this.code = code;
            this.out = out;
            this.err = err;
        }

        String text() { return new String(out, StandardCharsets.UTF_8); }
        String error() { return new String(err.length == 0 ? out : err, StandardCharsets.UTF_8); }
    }

    Result execute(String command, byte[] stdin, int timeoutSeconds, Operation operation) throws IOException;

    @Override
    void close();
}
