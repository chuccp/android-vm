package android.media.midi;

public abstract class MidiReceiver {
    private final int mMaxMessageSize;

    public MidiReceiver() { this(0); }
    public MidiReceiver(int maxMessageSize) { mMaxMessageSize = maxMessageSize; }
    public int getMaxMessageSize() { return mMaxMessageSize; }
    public abstract void onSend(byte[] msg, int offset, int count, long timestamp) throws java.io.IOException;
    public abstract void flush() throws java.io.IOException;
    public void onFlush() throws java.io.IOException { flush(); }
}
