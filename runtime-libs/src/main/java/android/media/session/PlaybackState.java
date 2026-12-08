package android.media.session;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

/** Immutable playback state exposed to media session and controller consumers. */
public final class PlaybackState implements Parcelable {
    public static final int STATE_NONE = 0;
    public static final int STATE_STOPPED = 1;
    public static final int STATE_PAUSED = 2;
    public static final int STATE_PLAYING = 3;
    public static final int STATE_FAST_FORWARDING = 4;
    public static final int STATE_REWINDING = 5;
    public static final int STATE_BUFFERING = 6;
    public static final int STATE_ERROR = 7;
    public static final int STATE_CONNECTING = 8;
    public static final int STATE_SKIPPING_TO_PREVIOUS = 9;
    public static final int STATE_SKIPPING_TO_NEXT = 10;
    public static final int STATE_SKIPPING_TO_QUEUE_ITEM = 11;

    public static final long PLAYBACK_POSITION_UNKNOWN = -1;

    public static final long ACTION_STOP = 1L << 0;
    public static final long ACTION_PAUSE = 1L << 1;
    public static final long ACTION_PLAY = 1L << 2;
    public static final long ACTION_REWIND = 1L << 3;
    public static final long ACTION_FAST_FORWARD = 1L << 4;
    public static final long ACTION_SKIP_TO_PREVIOUS = 1L << 5;
    public static final long ACTION_SKIP_TO_NEXT = 1L << 6;
    public static final long ACTION_SET_RATING = 1L << 7;
    public static final long ACTION_SEEK_TO = 1L << 8;
    public static final long ACTION_PLAY_PAUSE = 1L << 9;

    private final int mState;
    private final long mPosition;
    private final long mBufferedPosition;
    private final float mSpeed;
    private final long mUpdateTime;
    private final long mActions;
    private final CharSequence mErrorMessage;
    private final List<CustomAction> mCustomActions;
    private final Bundle mExtras;

    private PlaybackState(Builder builder) {
        mState = builder.mState;
        mPosition = builder.mPosition;
        mBufferedPosition = builder.mBufferedPosition;
        mSpeed = builder.mSpeed;
        mUpdateTime = builder.mUpdateTime;
        mActions = builder.mActions;
        mErrorMessage = builder.mErrorMessage;
        mCustomActions = new ArrayList<>(builder.mCustomActions);
        mExtras = builder.mExtras;
    }

    public int getState() {
        return mState;
    }

    public long getPosition() {
        return mPosition;
    }

    public long getBufferedPosition() {
        return mBufferedPosition;
    }

    public float getPlaybackSpeed() {
        return mSpeed;
    }

    public long getLastPositionUpdateTime() {
        return mUpdateTime;
    }

    public long getActions() {
        return mActions;
    }

    public List<CustomAction> getCustomActions() {
        return new ArrayList<>(mCustomActions);
    }

    public CharSequence getErrorMessage() {
        return mErrorMessage;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mState);
        dest.writeLong(mPosition);
        dest.writeLong(mBufferedPosition);
        dest.writeFloat(mSpeed);
        dest.writeLong(mUpdateTime);
        dest.writeLong(mActions);
        dest.writeString(mErrorMessage == null ? null : mErrorMessage.toString());
        dest.writeList(mCustomActions);
        dest.writeBundle(mExtras);
    }

    public static final class CustomAction implements Parcelable {
        private final String mAction;
        private final CharSequence mName;
        private final int mIcon;
        private final Bundle mExtras;

        public CustomAction(String action, CharSequence name, int icon) {
            this(action, name, icon, null);
        }

        public CustomAction(String action, CharSequence name, int icon,
                            Bundle extras) {
            if (action == null) throw new IllegalArgumentException("action is null");
            if (name == null) throw new IllegalArgumentException("name is null");
            mAction = action;
            mName = name;
            mIcon = icon;
            mExtras = extras;
        }

        private CustomAction(Builder builder) {
            this(builder.mAction, builder.mName, builder.mIcon, builder.mExtras);
        }

        public String getAction() {
            return mAction;
        }

        public CharSequence getName() {
            return mName;
        }

        public int getIcon() {
            return mIcon;
        }

        public Bundle getExtras() {
            return mExtras;
        }

        @Override
        public int describeContents() {
            return 0;
        }

        @Override
        public void writeToParcel(Parcel dest, int flags) {
            dest.writeString(mAction);
            dest.writeString(mName == null ? null : mName.toString());
            dest.writeInt(mIcon);
            dest.writeBundle(mExtras);
        }

        public static final class Builder {
            private final String mAction;
            private final CharSequence mName;
            private int mIcon;
            private Bundle mExtras;

            public Builder(String action, CharSequence name, int icon) {
                if (action == null) {
                    throw new IllegalArgumentException("action is null");
                }
                if (name == null) {
                    throw new IllegalArgumentException("name is null");
                }
                mAction = action;
                mName = name;
                mIcon = icon;
            }

            public Builder setExtras(Bundle extras) {
                mExtras = extras;
                return this;
            }

            public CustomAction build() {
                return new CustomAction(this);
            }
        }
    }

    public static final class Builder {
        private int mState;
        private long mPosition;
        private long mBufferedPosition;
        private float mSpeed;
        private long mUpdateTime;
        private long mActions;
        private CharSequence mErrorMessage;
        private final List<CustomAction> mCustomActions = new ArrayList<>();
        private Bundle mExtras;

        public Builder() {}

        public Builder(PlaybackState source) {
            if (source == null) return;
            mState = source.mState;
            mPosition = source.mPosition;
            mBufferedPosition = source.mBufferedPosition;
            mSpeed = source.mSpeed;
            mUpdateTime = source.mUpdateTime;
            mActions = source.mActions;
            mErrorMessage = source.mErrorMessage;
            mCustomActions.addAll(source.mCustomActions);
            mExtras = source.mExtras;
        }

        public Builder setState(int state, long position, float playbackSpeed,
                                long updateTime) {
            if (state < STATE_NONE || state > STATE_SKIPPING_TO_QUEUE_ITEM) {
                throw new IllegalArgumentException("invalid state");
            }
            if (position < PLAYBACK_POSITION_UNKNOWN) {
                throw new IllegalArgumentException("invalid position");
            }
            if (playbackSpeed < 0) {
                throw new IllegalArgumentException("invalid playback speed");
            }
            mState = state;
            mPosition = position;
            mSpeed = playbackSpeed;
            mUpdateTime = updateTime;
            return this;
        }

        public Builder setBufferedPosition(long bufferedPosition) {
            if (bufferedPosition < 0) {
                throw new IllegalArgumentException("invalid buffered position");
            }
            mBufferedPosition = bufferedPosition;
            return this;
        }

        public Builder setActions(long actions) {
            mActions = actions;
            return this;
        }

        public Builder addCustomAction(String action, String name, int icon) {
            mCustomActions.add(new CustomAction(action, name, icon));
            return this;
        }

        public Builder addCustomAction(CustomAction customAction) {
            if (customAction == null) {
                throw new IllegalArgumentException("customAction is null");
            }
            mCustomActions.add(customAction);
            return this;
        }

        public Builder setErrorMessage(CharSequence errorMessage) {
            mErrorMessage = errorMessage;
            return this;
        }

        public Builder setExtras(Bundle extras) {
            mExtras = extras;
            return this;
        }

        public PlaybackState build() {
            return new PlaybackState(this);
        }
    }
}
