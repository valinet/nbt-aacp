package org.nbtaacp.companion;

import java.io.IOException;

public final class InstallException extends IOException {
    private static final long serialVersionUID = 1L;

    InstallException(String message) { super(message); }
    InstallException(String message, Throwable cause) { super(message, cause); }
}
