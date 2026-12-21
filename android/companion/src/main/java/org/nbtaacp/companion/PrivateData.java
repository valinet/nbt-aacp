package org.nbtaacp.companion;

import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.regex.Pattern;

/** Skip credential files outright. Suppress a whole entry if it contains key or password material. */
final class PrivateData {
    static boolean sensitive(String path) {
        String p = path.toLowerCase(Locale.ROOT);
        if (p.endsWith(".tmp")) p=p.substring(0,p.length()-4);
        return p.matches(".*(?:[.]key(?:[.].*)?|[.]pem|[.]p12|[.]pfx|[.]pub|[.]keystore|/id_[^/]*|/authorized_keys|/wifi[.]conf|/wpa_supplicant[.]conf)$")
                || p.contains("/.ssh") || p.contains("password") || p.contains("secret") || p.contains("credential");
    }

    private static final Pattern SECRET = Pattern.compile(
            "(?i)-----BEGIN [^\\r\\n-]*(?:PRIVATE|PUBLIC) KEY-----|ssh-(?:rsa|ed25519) |ecdsa-sha2-|(?:password|passwd|psk|passphrase|token)[\\s\\x22']*[:=]");

    // Executables can contain SSH algorithm names or format strings without containing a key.
    private static final Pattern KEY_BLOCK = Pattern.compile("-----BEGIN [^\\r\\n-]*KEY-----[\\r\\n]+[a-zA-Z0-9+/=]{24,}");

    static boolean contains(byte[] data, byte[] password) {
        if (password!=null && password.length>0) {
            outer: for (int i=0; i<=data.length-password.length; i++) {
                for (int j=0; j<password.length; j++) if (data[i+j]!=password[j]) continue outer;
                return true;
            }
        }
        boolean elf=data.length>=4 && data[0]==127 && data[1]=='E' && data[2]=='L' && data[3]=='F';
        return (elf?KEY_BLOCK:SECRET).matcher(new String(data,StandardCharsets.ISO_8859_1)).find();
    }
}
