package org.diasurgical.devilutionx;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;

import java.security.KeyStore;
import java.util.Arrays;

import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** Encrypted, device-local SFTP credentials. No plaintext preference fallback. */
final class SaveSyncCredentials {
	private static final String ALIAS = "DevilutionXSaveSync";
	private static final String PREFERENCES = "save_sync_credentials";

	private SaveSyncCredentials() {}

	private static SecretKey key(boolean create) throws Exception {
		KeyStore store = KeyStore.getInstance("AndroidKeyStore");
		store.load(null);
		if (store.containsAlias(ALIAS))
			return (SecretKey) store.getKey(ALIAS, null);
		if (!create)
			return null;
		KeyGenerator generator = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
		generator.init(new KeyGenParameterSpec.Builder(ALIAS,
				KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
				.setBlockModes(KeyProperties.BLOCK_MODE_GCM)
				.setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
				.build());
		return generator.generateKey();
	}

	static byte[] load(Context context, String id) {
		if (Build.VERSION.SDK_INT < 23)
			return null;
		try {
			SharedPreferences preferences = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
			String encoded = preferences.getString(id, null);
			if (encoded == null)
				return null;
			byte[] data = Base64.decode(encoded, Base64.NO_WRAP);
			SecretKey secretKey = key(false);
			if (secretKey == null || data.length < 28)
				return null;
			Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
			cipher.init(Cipher.DECRYPT_MODE, secretKey, new GCMParameterSpec(128, data, 0, 12));
			cipher.updateAAD(id.getBytes(java.nio.charset.StandardCharsets.UTF_8));
			return cipher.doFinal(data, 12, data.length - 12);
		} catch (Exception ignored) {
			return null;
		}
	}

	static boolean store(Context context, String id, byte[] secret) {
		if (Build.VERSION.SDK_INT < 23)
			return false;
		try {
			SharedPreferences preferences = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE);
			if (secret.length == 0)
				return preferences.edit().remove(id).commit();
			Cipher cipher = Cipher.getInstance("AES/GCM/NoPadding");
			cipher.init(Cipher.ENCRYPT_MODE, key(true));
			cipher.updateAAD(id.getBytes(java.nio.charset.StandardCharsets.UTF_8));
			byte[] iv = cipher.getIV();
			if (iv.length != 12)
				return false;
			byte[] ciphertext = cipher.doFinal(secret);
			byte[] data = Arrays.copyOf(iv, iv.length + ciphertext.length);
			System.arraycopy(ciphertext, 0, data, iv.length, ciphertext.length);
			return preferences.edit().putString(id, Base64.encodeToString(data, Base64.NO_WRAP)).commit();
		} catch (Exception ignored) {
			return false;
		} finally {
			Arrays.fill(secret, (byte) 0);
		}
	}
}
