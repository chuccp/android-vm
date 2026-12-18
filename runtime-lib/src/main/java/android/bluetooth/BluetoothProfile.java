package android.bluetooth;

/** Minimal guest side BluetoothProfile constants. */
public interface BluetoothProfile {
    int STATE_DISCONNECTED = 0;
    int STATE_CONNECTING = 1;
    int STATE_CONNECTED = 2;
    int STATE_DISCONNECTING = 3;

    public interface ServiceListener {


        default void onServiceConnected(int a0, android.bluetooth.BluetoothProfile a1) {
        }

        default void onServiceDisconnected(int a0) {
        }
    }
}
