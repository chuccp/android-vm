package android.media.midi;

import android.app.Service;
import android.content.Intent;
import android.os.IBinder;

public abstract class MidiDeviceService extends Service {
    public static final String SERVICE_INTERFACE = "android.media.midi.MidiDeviceService";

    public MidiDeviceService() {}
    @Override public void onCreate() {}
    public abstract MidiReceiver[] onGetInputPortReceivers();
    public final MidiReceiver[] getOutputPortReceivers() { return new MidiReceiver[0]; }
    public final MidiDeviceInfo getDeviceInfo() { return null; }
    public void onDeviceStatusChanged(MidiDeviceStatus status) {}
    public void onClose() {}
    @Override public IBinder onBind(Intent intent) { return null; }
}
