package org.nbtaacp.companion;

import android.content.SharedPreferences;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.Arrays;
import java.util.Base64;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

final class Credentials {
    // Public factory default for NBT. Only a custom override is persisted.
    private static final String NBT_PASSWORD="ts&SK412";
    private static final String ALIAS = "companion-ssh";

    private static SecretKey key() throws Exception {
        KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        if (store.containsAlias(ALIAS)) return (SecretKey)store.getKey(ALIAS, null);
        KeyGenerator generator = KeyGenerator.getInstance("AES", "AndroidKeyStore");
        generator.init(new KeyGenParameterSpec.Builder(ALIAS,
                KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes("GCM").setEncryptionPaddings("NoPadding").build());
        return generator.generateKey();
    }

    static void save(SharedPreferences prefs, String password) throws Exception {
        SharedPreferences.Editor edit = prefs.edit().remove("iv").remove("secret");
        if (!password.isEmpty()) {
            Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
            cipher.init(Cipher.ENCRYPT_MODE, key());
            byte[] plain = password.getBytes(StandardCharsets.UTF_8);
            try {
                edit.putString("iv", Base64.getEncoder().encodeToString(cipher.getIV()))
                        .putString("secret", Base64.getEncoder().encodeToString(cipher.doFinal(plain)));
            } finally { Arrays.fill(plain, (byte)0); }
        }
        if (!edit.commit()) throw new java.io.IOException("Settings could not be saved.");
    }

    static char[] read(SharedPreferences prefs) throws Exception {
        if (!prefs.contains("secret")) return NBT_PASSWORD.toCharArray();
        Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
        cipher.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(128,
                Base64.getDecoder().decode(prefs.getString("iv", ""))));
        byte[] plain = cipher.doFinal(Base64.getDecoder().decode(prefs.getString("secret", "")));
        try { return new String(plain, StandardCharsets.UTF_8).toCharArray(); }
        finally { Arrays.fill(plain, (byte)0); }
    }
}
