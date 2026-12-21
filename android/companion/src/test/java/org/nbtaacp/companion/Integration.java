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
        CompanionApi client;
        try (UsbLink owner = new UsbLink(UsbLink.PORT)) {
            assert owner.port() == UsbLink.PORT;
            client = new CompanionApi(Path.of(args[1]), pins);
            assert client.usbState() == CompanionApi.UsbState.PORT_BUSY;
        }
        try (CompanionApi api = client) {
            for (int i=2; i<4; i++) {
                CompanionApi.Transport via = api.connect("127.0.0.1", Integer.parseInt(args[i]),
                        "fixture".toCharArray(), (h,p,f) -> true, null);
                assert api.usbState() != CompanionApi.UsbState.PORT_BUSY;
                assert via == (i==2 ? CompanionApi.Transport.NETWORK : CompanionApi.Transport.USB);
                assert api.slots().target.equals("b");
                System.out.println("SSH race and slot reads passed via " + via);
            }
        }
        assert client.usbState() == CompanionApi.UsbState.OFF;
        try (UsbLink next = new UsbLink(UsbLink.PORT)) {
            assert next.port() == UsbLink.PORT;
        }
        System.out.println("Busy USB port, retry and listener cleanup passed");
    }
}
