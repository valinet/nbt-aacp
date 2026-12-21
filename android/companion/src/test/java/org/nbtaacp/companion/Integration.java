package org.nbtaacp.companion;

import java.net.Socket;
import java.nio.file.Files;
import java.nio.file.Path;

public final class Integration {
    public static void main(String[] args) throws Exception {
        if (args[0].equals("usb")) {
            try (UsbLink link = new UsbLink(0)) {
                Files.write(Path.of(args[1]), AdbRepairKey.generate());
                System.out.println(link.port());
                try (Socket s = link.claim(20000, new Operation(x -> {}))) {
                    s.setSoTimeout(5000);
                    byte[] banner = Installer.ascii("SSH-2.0-double\r\n");
                    assert java.util.Arrays.equals(banner, s.getInputStream().readNBytes(banner.length));
                    byte[] data = new byte[65536];
                    new java.util.Random(42).nextBytes(data);
                    s.getOutputStream().write(data);
                    assert java.util.Arrays.equals(data, s.getInputStream().readNBytes(data.length));
                }
            }
            return;
        }
        CompanionApi.PinStore pins = new CompanionApi.PinStore() {
            String saved;
            public String load(String id) { return saved; }
            public synchronized String pinIfAbsent(String id, String value) {
                if (saved == null) saved = value;
                return saved;
            }
        };
        try (CompanionApi api = new CompanionApi(Path.of(args[1]), pins)) {
            for (int i=2; i<4; i++) {
                CompanionApi.Transport via = api.connect("127.0.0.1", Integer.parseInt(args[i]),
                        "fixture".toCharArray(), (h,p,f) -> true, null);
                assert via == (i==2 ? CompanionApi.Transport.NETWORK : CompanionApi.Transport.USB);
                assert api.slots().target.equals("b");
                System.out.println("SSH race and slot reads passed via " + via);
            }
        }
    }
}
