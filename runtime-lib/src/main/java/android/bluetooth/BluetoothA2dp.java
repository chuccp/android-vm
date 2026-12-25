package android.bluetooth;

/** Guest side BluetoothA2dp profile：连接设备/状态投影自宿主快照。 */
public class BluetoothA2dp implements BluetoothProfile {
    public static final int STATE_PLAYING = 10;
    public static final int STATE_NOT_PLAYING = 11;

    public java.util.List<BluetoothDevice> getConnectedDevices() {
        return BluetoothAdapter.connectedAudioDevices(true);
    }

    public java.util.List<BluetoothDevice> getDevicesMatchingConnectionStates(int[] states) {
        java.util.ArrayList<BluetoothDevice> out = new java.util.ArrayList<BluetoothDevice>();
        if (states == null) return out;
        int current = getConnectionState(null);
        for (int state : states) {
            if (state == current) {
                out.addAll(getConnectedDevices());
                break;
            }
        }
        return out;
    }

    public int getConnectionState(BluetoothDevice device) {
        BluetoothAdapter adapter = BluetoothAdapter.getDefaultAdapter();
        if (adapter == null || !adapter.isEnabled()) return STATE_DISCONNECTED;
        if (device == null) {
            return adapter.getProfileConnectionState(BluetoothProfile.A2DP);
        }
        for (BluetoothDevice d : getConnectedDevices()) {
            if (d.equals(device)) return STATE_CONNECTED;
        }
        return STATE_DISCONNECTED;
    }

    public boolean isA2dpPlaying(BluetoothDevice device) {
        if (getConnectionState(device) != STATE_CONNECTED) return false;
        return BluetoothAdapter.snapshotInt("audio.musicActive", 0) != 0;
    }
}
