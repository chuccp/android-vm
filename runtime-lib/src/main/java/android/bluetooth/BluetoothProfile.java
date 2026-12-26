package android.bluetooth;

/** Minimal guest side BluetoothProfile constants. */
public interface BluetoothProfile {
    int STATE_DISCONNECTED = 0;
    int STATE_CONNECTING = 1;
    int STATE_CONNECTED = 2;
    int STATE_DISCONNECTING = 3;

    int HEADSET = 1;
    int A2DP = 2;
    int HEALTH = 3;
    int GATT = 7;
    int GATT_SERVER = 8;
    int A2DP_SINK = 21;
    int AVRCP_CONTROLLER = 12;
    int AVRCP = 17;

    default java.util.List<BluetoothDevice> getConnectedDevices() {
        return new java.util.ArrayList<>();
    }

    default java.util.List<BluetoothDevice> getDevicesMatchingConnectionStates(int[] states) {
        return new java.util.ArrayList<>();
    }

    default int getConnectionState(BluetoothDevice device) {
        return STATE_DISCONNECTED;
    }

    public interface ServiceListener {


        default void onServiceConnected(int a0, android.bluetooth.BluetoothProfile a1) {
        }

        default void onServiceDisconnected(int a0) {
        }
    }
}
