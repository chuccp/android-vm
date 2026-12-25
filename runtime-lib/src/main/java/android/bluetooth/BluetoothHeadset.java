package android.bluetooth;

/** Guest side BluetoothHeadset profile：连接设备/状态投影自宿主快照。 */
public class BluetoothHeadset implements BluetoothProfile {
    public static final int STATE_AUDIO_CONNECTED = 12;
    public static final int STATE_AUDIO_DISCONNECTED = 10;

    public java.util.List<BluetoothDevice> getConnectedDevices() {
        return BluetoothAdapter.connectedAudioDevices(false);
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
            return adapter.getProfileConnectionState(BluetoothProfile.HEADSET);
        }
        for (BluetoothDevice d : getConnectedDevices()) {
            if (d.equals(device)) return STATE_CONNECTED;
        }
        return STATE_DISCONNECTED;
    }

    public boolean isAudioConnected(BluetoothDevice device) {
        return getConnectionState(device) == STATE_CONNECTED;
    }

    public boolean startVoiceRecognition(BluetoothDevice device) { return false; }
    public boolean stopVoiceRecognition(BluetoothDevice device) { return false; }
}
