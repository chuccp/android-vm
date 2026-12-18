package android.media.session;

import android.os.Bundle;
import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.List;

/** State of media playback for a session. */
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

    public static final long ACTION_STOP = 1L;
    public static final long ACTION_PAUSE = 2L;
    public static final long ACTION_PLAY = 4L;
    public static final long ACTION_REWIND = 8L;
    public static final long ACTION_SKIP_TO_PREVIOUS = 16L;
    public static final long ACTION_SKIP_TO_NEXT = 32L;
    public static final long ACTION_FAST_FORWARD = 64L;
    public static final long ACTION_SET_RATING = 128L;
    public static final long ACTION_SEEK_TO = 256L;
    public static final long ACTION_PLAY_PAUSE = 512L;
    public static final long ACTION_PLAY_FROM_MEDIA_ID = 1024L;
    public static final long ACTION_PLAY_FROM_SEARCH = 2048L;
    public static final long ACTION_SKIP_TO_QUEUE_ITEM = 4096L;
    public static final long ACTION_PLAY_FROM_URI = 8192L;
    public static final long ACTION_PREPARE = 16384L;
    public static final long ACTION_PREPARE_FROM_MEDIA_ID = 32768L;
    public static final long ACTION_PREPARE_FROM_SEARCH = 65536L;
    public static final long ACTION_PREPARE_FROM_URI = 131072L;

    public static final int PLAYBACK_POSITION_UNKNOWN = -1;

    private final int mState;
    private final long mPosition;
    private final long mBufferedPosition;
    private final float mSpeed;
    private final long mUpdateTime;
    private final long mActions;
    private final List<CustomAction> mCustomActions;
    private final CharSequence mErrorMessage;
    private final Bundle mExtras;
    private final long mActiveQueueItemId;

    private PlaybackState(Builder builder) {
        mState = builder.mState;
        mPosition = builder.mPosition;
        mBufferedPosition = builder.mBufferedPosition;
        mSpeed = builder.mSpeed;
        mUpdateTime = builder.mUpdateTime;
        mActions = builder.mActions;
        mCustomActions = new ArrayList<CustomAction>(builder.mCustomActions);
        mErrorMessage = builder.mErrorMessage;
        mExtras = builder.mExtras == null ? null : new Bundle(builder.mExtras);
        mActiveQueueItemId = builder.mActiveQueueItemId;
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
        return new ArrayList<CustomAction>(mCustomActions);
    }

    public CharSequence getErrorMessage() {
        return mErrorMessage;
    }

    public Bundle getExtras() {
        return mExtras;
    }

    public long getActiveQueueItemId() {
        return mActiveQueueItemId;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    private PlaybackState(Parcel in) {
        ClassLoader loader = PlaybackState.class.getClassLoader();
        mState = in.readInt();
        mPosition = in.readLong();
        mBufferedPosition = in.readLong();
        mSpeed = in.readFloat();
        mUpdateTime = in.readLong();
        mActions = in.readLong();
        ArrayList<CustomAction> customActions = new ArrayList<CustomAction>();
        in.readTypedList(customActions, CustomAction.CREATOR);
        mCustomActions = customActions;
        mErrorMessage = (CharSequence) in.readValue(loader);
        mExtras = in.readBundle(loader);
        mActiveQueueItemId = in.readLong();
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeInt(mState);
        dest.writeLong(mPosition);
        dest.writeLong(mBufferedPosition);
        dest.writeFloat(mSpeed);
        dest.writeLong(mUpdateTime);
        dest.writeLong(mActions);
        dest.writeTypedList(mCustomActions);
        dest.writeValue(mErrorMessage);
        dest.writeBundle(mExtras);
        dest.writeLong(mActiveQueueItemId);
    }

    public static final Parcelable.Creator<PlaybackState> CREATOR =
            new Parcelable.Creator<PlaybackState>() {
                @Override
                public PlaybackState createFromParcel(Parcel source) {
                    return new PlaybackState(source);
                }

                @Override
                public PlaybackState[] newArray(int size) {
                    return new PlaybackState[size];
                }
            };

    /** Custom action attached to a playback state. */
    public static final class CustomAction implements Parcelable {
        private final String mAction;
        private final CharSequence mName;
        private final int mIcon;
        private final Bundle mExtras;

        private CustomAction(String action, CharSequence name, int icon,
                             Bundle extras) {
            mAction = action;
            mName = name;
            mIcon = icon;
            mExtras = extras;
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
            dest.writeValue(mName);
            dest.writeInt(mIcon);
            dest.writeBundle(mExtras);
        }

        public static final Parcelable.Creator<CustomAction> CREATOR =
                new Parcelable.Creator<CustomAction>() {
                    @Override
                    public CustomAction createFromParcel(Parcel source) {
                        ClassLoader loader = CustomAction.class.getClassLoader();
                        String action = source.readString();
                        CharSequence name = (CharSequence) source.readValue(loader);
                        int icon = source.readInt();
                        Bundle extras = source.readBundle(loader);
                        return new CustomAction(action, name, icon, extras);
                    }

                    @Override
                    public CustomAction[] newArray(int size) {
                        return new CustomAction[size];
                    }
                };

        public static final class Builder {
            private final String mAction;
            private final CharSequence mName;
            private final int mIcon;
            private Bundle mExtras;

            public Builder(String action, CharSequence name, int icon) {
                if (action == null) {
                    throw new IllegalArgumentException("You must specify an action");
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
                return new CustomAction(mAction, mName, mIcon, mExtras);
            }
        }
    }

    /** Builder for {@link PlaybackState}. */
    public static final class Builder {
        private int mState;
        private long mPosition;
        private long mBufferedPosition;
        private float mSpeed;
        private long mUpdateTime;
        private long mActions;
        private final ArrayList<CustomAction> mCustomActions =
                new ArrayList<CustomAction>();
        private CharSequence mErrorMessage;
        private Bundle mExtras;
        private long mActiveQueueItemId = -1;

        public Builder() {
        }

        public Builder(PlaybackState source) {
            if (source != null) {
                mState = source.mState;
                mPosition = source.mPosition;
                mBufferedPosition = source.mBufferedPosition;
                mSpeed = source.mSpeed;
                mUpdateTime = source.mUpdateTime;
                mActions = source.mActions;
                mCustomActions.addAll(source.mCustomActions);
                mErrorMessage = source.mErrorMessage;
                mExtras = source.mExtras;
                mActiveQueueItemId = source.mActiveQueueItemId;
            }
        }

        public Builder setState(int state, long position, float playbackSpeed,
                                long updateTime) {
            mState = state;
            mPosition = position < 0 ? PLAYBACK_POSITION_UNKNOWN : position;
            mSpeed = playbackSpeed;
            mUpdateTime = updateTime;
            return this;
        }

        public Builder setState(int state, long position, float playbackSpeed) {
            return setState(state, position, playbackSpeed, 0L);
        }

        public Builder setBufferedPosition(long bufferedPosition) {
            mBufferedPosition = bufferedPosition;
            return this;
        }

        public Builder setActions(long actions) {
            mActions = actions;
            return this;
        }

        public Builder addCustomAction(String action, String name, int icon) {
            return addCustomAction(new CustomAction(action, name, icon, null));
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

        public Builder setActiveQueueItemId(long id) {
            mActiveQueueItemId = id;
            return this;
        }

        public PlaybackState build() {
            return new PlaybackState(this);
        }
    }
}