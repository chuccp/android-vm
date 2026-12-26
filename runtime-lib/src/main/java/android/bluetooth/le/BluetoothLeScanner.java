package android.bluetooth.le;

import java.util.List;

/** Guest side BluetoothLeScanner（宿主未实现 BLE 扫描时 no-op）。 */
public final class BluetoothLeScanner {
    public static final String EXTRA_CALLBACK_TYPE =
            "android.bluetooth.le.extra.CALLBACK_TYPE";
    public static final String EXTRA_ERROR_CODE =
            "android.bluetooth.le.extra.ERROR_CODE";
    public static final String EXTRA_LIST_SCAN_RESULT =
            "android.bluetooth.le.extra.LIST_SCAN_RESULT";

    public BluetoothLeScanner() {}

    public void startScan(ScanCallback callback) {}

    public void startScan(List<ScanFilter> filters, ScanSettings settings,
                          ScanCallback callback) {}

    public int startScan(List<ScanFilter> filters, ScanSettings settings,
                         android.app.PendingIntent callbackIntent) {
        return 0;
    }

    public void stopScan(ScanCallback callback) {}

    public void stopScan(android.app.PendingIntent callbackIntent) {}

    public void flushPendingScanResults(ScanCallback callback) {}
}