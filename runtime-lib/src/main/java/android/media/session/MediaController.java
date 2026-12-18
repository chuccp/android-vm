package android.media.session;

import android.content.Context;
import android.media.MediaMetadata;
import android.os.Bundle;
import android.os.Handler;

import java.util.ArrayList;
import java.util.List;

/** Client-side controller for a {@link MediaSession}. */
public final class MediaController {
    private final Context mContext;
    private final MediaSession.Token mToken;
    private final MediaSession mSession;
    private final List<Callback> mCallbacks = new ArrayList<Callback>();
    private final TransportControls mTransportControls;

    public MediaController(Context context, MediaSession.Token token) {
        mContext = context;
        mToken = token;
        mSession = token != null ? token.GetSession() : null;
        if (mSession != null) {
            mSession.AddController(this);
        }
        mTransportControls = new TransportControls(this);
    }

    public MediaSession.Token getSessionToken() {
        return mToken;
    }

    public TransportControls getTransportControls() {
        return mTransportControls;
    }

    public PlaybackState getPlaybackState() {
        return mSession != null ? mSession.getPlaybackState() : null;
    }

    public MediaMetadata getMetadata() {
        return mSession != null ? mSession.getMetadata() : null;
    }

    public void registerCallback(Callback callback) {
        registerCallback(callback, null);
    }

    public void registerCallback(Callback callback, Handler handler) {
        if (callback != null && !mCallbacks.contains(callback)) {
            mCallbacks.add(callback);
        }
    }

    public void unregisterCallback(Callback callback) {
        mCallbacks.remove(callback);
    }

    public void sendCommand(String command, Bundle args, ResultReceiver cb) {
        if (cb != null) cb.onCommandResult(command, null, null);
    }

    public void adjustVolume(int direction, int flags) {
    }

    public void setVolumeTo(int value, int flags) {
    }

    public void setSessionActivity(android.app.PendingIntent intent) {
    }

    void dispatchPlaybackStateChanged(PlaybackState state) {
        for (Callback callback : new ArrayList<Callback>(mCallbacks)) {
            callback.onPlaybackStateChanged(state);
        }
    }

    void dispatchMetadataChanged(MediaMetadata metadata) {
        for (Callback callback : new ArrayList<Callback>(mCallbacks)) {
            callback.onMetadataChanged(metadata);
        }
    }

    public void release() {
        mCallbacks.clear();
        if (mSession != null) mSession.RemoveController(this);
    }

    /** Base callback for controller state changes. */
    public static abstract class Callback {
        public void onSessionDestroyed() {
        }

        public void onPlaybackStateChanged(PlaybackState state) {
        }

        public void onMetadataChanged(MediaMetadata metadata) {
        }

        public void onQueueChanged(List<MediaSession.QueueItem> queue) {
        }

        public void onQueueTitleChanged(CharSequence title) {
        }

        public void onSessionEvent(String event, Bundle extras) {
        }

        public void onExtrasChanged(Bundle extras) {
        }
    }

    /** Transport commands sent back to the session callback. */
    public static final class TransportControls {
        private final MediaController mController;

        TransportControls(MediaController controller) {
            mController = controller;
        }

        public void play() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onPlay();
            }
        }

        public void pause() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onPause();
            }
        }

        public void stop() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onStop();
            }
        }

        public void seekTo(long pos) {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onSeekTo(pos);
            }
        }

        public void sendCustomAction(String action, Bundle args) {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onCustomAction(action, args);
            }
        }

        public void skipToNext() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onSkipToNext();
            }
        }

        public void skipToPrevious() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onSkipToPrevious();
            }
        }

        public void fastForward() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onFastForward();
            }
        }

        public void rewind() {
            MediaSession session = mController.mSession;
            if (session != null && session.GetCallback() != null) {
                session.GetCallback().onRewind();
            }
        }
    }

    /** Result callback for custom controller commands. */
    public interface ResultReceiver {
        void onCommandResult(String command, Object args, Bundle result);
    }

    public final class PlaybackInfo implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public static final int PLAYBACK_TYPE_LOCAL = 1;
        public static final int PLAYBACK_TYPE_REMOTE = 2;

        public PlaybackInfo() {
        }

        public int getPlaybackType() {
            return 0;
        }

        public int getVolumeControl() {
            return 0;
        }

        public int getMaxVolume() {
            return 0;
        }

        public int getCurrentVolume() {
            return 0;
        }

        public android.media.AudioAttributes getAudioAttributes() {
            return null;
        }

        public java.lang.String getVolumeControlId() {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }
}