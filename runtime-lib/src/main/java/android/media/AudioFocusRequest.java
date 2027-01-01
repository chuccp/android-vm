package android.media;

/** Guest-side android.media.AudioFocusRequest with AOSP-compatible builder semantics. */
public final class AudioFocusRequest {

    private final int mFocusGain;
    private final AudioAttributes mAttributes;
    private final boolean mPauseWhenDucked;
    private final boolean mAcceptsDelayedFocusGain;
    private final AudioManager.OnAudioFocusChangeListener mListener;
    private final android.os.Handler mHandler;

    AudioFocusRequest(Builder b) {
        mFocusGain = b.mFocusGain;
        mAttributes = b.mAttributes;
        mPauseWhenDucked = b.mPauseWhenDucked;
        mAcceptsDelayedFocusGain = b.mAcceptsDelayedFocusGain;
        mListener = b.mListener;
        mHandler = b.mHandler;
    }

    public AudioAttributes getAudioAttributes() {
        return mAttributes;
    }

    public int getFocusGain() {
        return mFocusGain;
    }

    public boolean willPauseWhenDucked() {
        return mPauseWhenDucked;
    }

    public boolean acceptsDelayedFocusGain() {
        return mAcceptsDelayedFocusGain;
    }

    public static final class Builder {
        private int mFocusGain;
        private AudioAttributes mAttributes;
        private boolean mPauseWhenDucked = false;
        private boolean mAcceptsDelayedFocusGain = false;
        private AudioManager.OnAudioFocusChangeListener mListener;
        private android.os.Handler mHandler;

        public Builder(int focusGain) {
            mFocusGain = focusGain;
        }

        public Builder(AudioFocusRequest request) {
            mFocusGain = request.mFocusGain;
            mAttributes = request.mAttributes;
            mPauseWhenDucked = request.mPauseWhenDucked;
            mAcceptsDelayedFocusGain = request.mAcceptsDelayedFocusGain;
            mListener = request.mListener;
            mHandler = request.mHandler;
        }

        public Builder setFocusGain(int focusGain) {
            mFocusGain = focusGain;
            return this;
        }

        public Builder setOnAudioFocusChangeListener(AudioManager.OnAudioFocusChangeListener listener) {
            mListener = listener;
            mHandler = null;
            return this;
        }

        public Builder setOnAudioFocusChangeListener(AudioManager.OnAudioFocusChangeListener listener,
                android.os.Handler handler) {
            mListener = listener;
            mHandler = handler;
            return this;
        }

        public Builder setAudioAttributes(AudioAttributes attributes) {
            mAttributes = attributes;
            return this;
        }

        public Builder setWillPauseWhenDucked(boolean pauseOnDuck) {
            mPauseWhenDucked = pauseOnDuck;
            return this;
        }

        public Builder setAcceptsDelayedFocusGain(boolean acceptsDelayedFocusGain) {
            mAcceptsDelayedFocusGain = acceptsDelayedFocusGain;
            return this;
        }

        public Builder setForceDucking(boolean forceDucking) {
            return this;
        }

        public AudioFocusRequest build() {
            return new AudioFocusRequest(this);
        }
    }
}
