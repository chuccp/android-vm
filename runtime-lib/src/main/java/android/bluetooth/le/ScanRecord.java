package android.bluetooth.le;

import android.bluetooth.BluetoothDevice;
import android.os.ParcelUuid;
import android.util.SparseArray;
import java.util.ArrayList;
import java.util.List;

/** Guest side minimal ScanRecord（AOSP public surface）。 */
public final class ScanRecord {
    private static final ScanRecord EMPTY = new ScanRecord();

    public static ScanRecord empty() { return EMPTY; }

    public ScanRecord() {
    }

    public byte[] getBytes() { return new byte[0]; }
    public String getDeviceName() { return null; }
    public int getAdvertiseFlags() { return -1; }
    public List<ParcelUuid> getServiceUuids() { return new ArrayList<ParcelUuid>(); }
    public List<ParcelUuid> getServiceSolicitationUuids() { return new ArrayList<ParcelUuid>(); }
    public SparseArray<byte[]> getManufacturerSpecificData() { return new SparseArray<byte[]>(); }
    public byte[] getManufacturerSpecificData(int manufacturerId) { return null; }
    public byte[] getServiceData(ParcelUuid serviceDataUuid) { return null; }
    public java.util.Map<ParcelUuid, byte[]> getServiceData() {
        return new java.util.HashMap<ParcelUuid, byte[]>();
    }
    public int getTxPowerLevel() { return Integer.MIN_VALUE; }
}