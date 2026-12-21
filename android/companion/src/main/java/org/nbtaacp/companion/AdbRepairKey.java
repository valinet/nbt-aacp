package org.nbtaacp.companion;

import java.io.IOException;
import java.math.BigInteger;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.security.GeneralSecurityException;
import java.security.KeyPairGenerator;
import java.security.interfaces.RSAPrivateCrtKey;
import java.security.spec.RSAKeyGenParameterSpec;
import java.util.Base64;

final class AdbRepairKey {
    private static final int WORDS = 64;
    private static final String COMMENT = "nbt-usblink";

    private AdbRepairKey() {}

    static byte[] generate() throws IOException {
        try {
            KeyPairGenerator generator = KeyPairGenerator.getInstance("RSA");
            generator.initialize(new RSAKeyGenParameterSpec(2048, RSAKeyGenParameterSpec.F4));
            RSAPrivateCrtKey key = (RSAPrivateCrtKey) generator.generateKeyPair().getPrivate();
            BigInteger modulus = key.getModulus();
            BigInteger wordBase = BigInteger.ONE.shiftLeft(32);
            int n0inv = modulus.mod(wordBase).modInverse(wordBase).negate().intValue();
            BigInteger rr = BigInteger.ONE.shiftLeft(64 * WORDS).mod(modulus);
            ByteBuffer publicKey = ByteBuffer.allocate(8 + 8 * WORDS + 4).order(ByteOrder.LITTLE_ENDIAN);
            publicKey.putInt(WORDS).putInt(n0inv);
            putLittleEndian(publicKey, modulus);
            putLittleEndian(publicKey, rr);
            publicKey.putInt(key.getPublicExponent().intValueExact());
            String publicLine = Base64.getEncoder().encodeToString(publicKey.array()) + " " + COMMENT;
            return Installer.ascii("USBLINK-KEY 1\nn " + pad(modulus) + "\nd " + pad(key.getPrivateExponent()) +
                    "\npub " + publicLine + "\n");
        } catch (GeneralSecurityException e) {
            throw new InstallException("Could not generate an individual USB repair key.", e);
        }
    }

    private static String pad(BigInteger value) {
        String hex = value.toString(16);
        return "0".repeat(8 * WORDS - hex.length()) + hex;
    }

    private static void putLittleEndian(ByteBuffer out, BigInteger value) {
        byte[] bigEndian = value.toByteArray();
        for (int i = 0; i < 4 * WORDS; i++) {
            int index = bigEndian.length - i - 1;
            out.put(index < 0 ? (byte) 0 : bigEndian[index]);
        }
    }
}
