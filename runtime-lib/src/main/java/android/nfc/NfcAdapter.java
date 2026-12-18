package android.nfc;

/**
 * Guest 侧 android.nfc.NfcAdapter（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class NfcAdapter {

    public static final java.lang.String ACTION_ADAPTER_STATE_CHANGED = "android.nfc.action.ADAPTER_STATE_CHANGED";
    public static final java.lang.String ACTION_NDEF_DISCOVERED = "android.nfc.action.NDEF_DISCOVERED";
    public static final java.lang.String ACTION_PREFERRED_PAYMENT_CHANGED = "android.nfc.action.PREFERRED_PAYMENT_CHANGED";
    public static final java.lang.String ACTION_TAG_DISCOVERED = "android.nfc.action.TAG_DISCOVERED";
    public static final java.lang.String ACTION_TECH_DISCOVERED = "android.nfc.action.TECH_DISCOVERED";
    public static final java.lang.String ACTION_TRANSACTION_DETECTED = "android.nfc.action.TRANSACTION_DETECTED";
    public static final java.lang.String EXTRA_ADAPTER_STATE = "android.nfc.extra.ADAPTER_STATE";
    public static final java.lang.String EXTRA_AID = "android.nfc.extra.AID";
    public static final java.lang.String EXTRA_DATA = "android.nfc.extra.DATA";
    public static final java.lang.String EXTRA_ID = "android.nfc.extra.ID";
    public static final java.lang.String EXTRA_NDEF_MESSAGES = "android.nfc.extra.NDEF_MESSAGES";
    public static final java.lang.String EXTRA_PREFERRED_PAYMENT_CHANGED_REASON = "android.nfc.extra.PREFERRED_PAYMENT_CHANGED_REASON";
    public static final java.lang.String EXTRA_READER_PRESENCE_CHECK_DELAY = "presence";
    public static final java.lang.String EXTRA_SECURE_ELEMENT_NAME = "android.nfc.extra.SECURE_ELEMENT_NAME";
    public static final java.lang.String EXTRA_TAG = "android.nfc.extra.TAG";
    public static final int FLAG_LISTEN_DISABLE = 0;
    public static final int FLAG_LISTEN_KEEP = -2147483648;
    public static final int FLAG_LISTEN_NFC_PASSIVE_A = 1;
    public static final int FLAG_LISTEN_NFC_PASSIVE_B = 2;
    public static final int FLAG_LISTEN_NFC_PASSIVE_F = 4;
    public static final int FLAG_READER_DISABLE = 0;
    public static final int FLAG_READER_KEEP = -2147483648;
    public static final int FLAG_READER_NFC_A = 1;
    public static final int FLAG_READER_NFC_B = 2;
    public static final int FLAG_READER_NFC_BARCODE = 16;
    public static final int FLAG_READER_NFC_F = 4;
    public static final int FLAG_READER_NFC_V = 8;
    public static final int FLAG_READER_NO_PLATFORM_SOUNDS = 256;
    public static final int FLAG_READER_SKIP_NDEF_CHECK = 128;
    public static final int PREFERRED_PAYMENT_CHANGED = 2;
    public static final int PREFERRED_PAYMENT_LOADED = 1;
    public static final int PREFERRED_PAYMENT_UPDATED = 3;
    public static final int STATE_OFF = 1;
    public static final int STATE_ON = 3;
    public static final int STATE_TURNING_OFF = 4;
    public static final int STATE_TURNING_ON = 2;

    public NfcAdapter() {
    }

    public static android.nfc.NfcAdapter getDefaultAdapter(android.content.Context a0) {
        return null;
    }

    public boolean isEnabled() {
        return false;
    }

    public boolean isObserveModeSupported() {
        return false;
    }

    public boolean isObserveModeEnabled() {
        return false;
    }

    public boolean setObserveModeEnabled(boolean a0) {
        return false;
    }

    public void enableForegroundDispatch(android.app.Activity a0, android.app.PendingIntent a1, android.content.IntentFilter[] a2, java.lang.String[][] a3) {
    }

    public void disableForegroundDispatch(android.app.Activity a0) {
    }

    public void enableReaderMode(android.app.Activity a0, android.nfc.NfcAdapter.ReaderCallback a1, int a2, android.os.Bundle a3) {
    }

    public void disableReaderMode(android.app.Activity a0) {
    }

    public void setDiscoveryTechnology(android.app.Activity a0, int a1, int a2) {
    }

    public void resetDiscoveryTechnology(android.app.Activity a0) {
    }

    public boolean isSecureNfcSupported() {
        return false;
    }

    public android.nfc.NfcAntennaInfo getNfcAntennaInfo() {
        return null;
    }

    public boolean isSecureNfcEnabled() {
        return false;
    }

    public boolean isReaderOptionSupported() {
        return false;
    }

    public boolean isReaderOptionEnabled() {
        return false;
    }

    public boolean ignore(android.nfc.Tag a0, int a1, android.nfc.NfcAdapter.OnTagRemovedListener a2, android.os.Handler a3) {
        return false;
    }

    public interface CreateBeamUrisCallback {

        default android.net.Uri[] createBeamUris(android.nfc.NfcEvent a0) {
            return null;
        }
    }

    public interface CreateNdefMessageCallback {

        default android.nfc.NdefMessage createNdefMessage(android.nfc.NfcEvent a0) {
            return null;
        }
    }

    public interface OnNdefPushCompleteCallback {

        default void onNdefPushComplete(android.nfc.NfcEvent a0) {
        }
    }

    public interface OnTagRemovedListener {

        default void onTagRemoved() {
        }
    }

    public interface ReaderCallback {

        default void onTagDiscovered(android.nfc.Tag a0) {
        }
    }
}
