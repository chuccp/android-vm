package android.bluetooth.le;

import android.bluetooth.BluetoothDevice;
import android.os.Parcel;
import android.os.Parcelable;

/** Guest side minimal ScanResult（AOSP public surface）。 */
public final class ScanResult implements Parcelable {
    public static final int DATA_COMPLETE = 0;
    public static final int DATA_TRUNCATED = 2;
    public static final int PERIODIC_INTERVAL_NOT_PRESENT = 0;
    public static final int PHY_UNUSED = 0;
    public static final int SID_NOT_PRESENT = 255;
    public static final int TX_POWER_NOT_PRESENT = 127;

    public static final Parcelable.Creator<ScanResult> CREATOR =
            new Parcelable.Creator<ScanResult>() {
                @Override public ScanResult createFromParcel(Parcel source) { return null; }
                @Override public ScanResult[] newArray(int size) { return new ScanResult[size]; }
            };

    private final BluetoothDevice mDevice;
    private final ScanRecord mScanRecord;
    private final int mRssi;
    private final long mTimestampNanos;

    public ScanResult(BluetoothDevice device, ScanRecord scanRecord, int rssi,
                      long timestampNanos) {
        mDevice = device;
        mScanRecord = scanRecord;
        mRssi = rssi;
        mTimestampNanos = timestampNanos;
    }

    public ScanResult(BluetoothDevice device, int eventType, int txPower, int rssi,
                      int periodicAdvertisingInterval, int primaryPhy, int secondaryPhy,
                      int advertisingSid, ScanRecord scanRecord, long timestampNanos) {
        this(device, scanRecord, rssi, timestampNanos);
    }

    @Override public void writeToParcel(Parcel dest, int flags) {}
    @Override public int describeContents() { return 0; }

    public BluetoothDevice getDevice() { return mDevice; }
    public ScanRecord getScanRecord() { return mScanRecord; }
    public int getRssi() { return mRssi; }
    public long getTimestampNanos() { return mTimestampNanos; }
    public boolean isLegacy() { return true; }
    public boolean isConnectable() { return true; }
    public int getDataStatus() { return DATA_COMPLETE; }
    public int getPrimaryPhy() { return 1; }
    public int getSecondaryPhy() { return 0; }
    public int getAdvertisingSid() { return SID_NOT_PRESENT; }
    public int getTxPower() { return TX_POWER_NOT_PRESENT; }
    public int getPeriodicAdvertisingInterval() { return PERIODIC_INTERVAL_NOT_PRESENT; }
}