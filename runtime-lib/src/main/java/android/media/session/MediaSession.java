package android.media.session;

import android.content.Context;
import android.media.MediaMetadata;
import android.os.Bundle;

import java.util.ArrayList;
import java.util.List;

/** Guest media session state and callback dispatch. */
public final class MediaSession {
    private final Context mContext;
    private final String mTag;
    private final Token mToken;
    private Callback mCallback;
    private boolean mActive;
    private MediaMetadata mMetadata;
    private PlaybackState mPlaybackState;
    private final List<MediaController> mControllers = new ArrayList<MediaController>();

    public MediaSession(Context context, String tag) {
        mContext = context;
        mTag = tag;
        mToken = new Token(this);
    }

    public MediaController getController() {
        return new MediaController(mContext, mToken);
    }

    public void setCallback(Callback callback) {
        mCallback = callback;
    }

    public void setCallback(Callback callback, android.os.Handler handler) {
        mCallback = callback;
    }

    public void setActive(boolean active) {
        mActive = active;
    }

    public boolean isActive() {
        return mActive;
    }

    public void setMetadata(MediaMetadata metadata) {
        mMetadata = metadata;
        for (MediaController controller : SnapshotControllers()) {
            controller.dispatchMetadataChanged(metadata);
        }
    }

    public void setPlaybackState(PlaybackState state) {
        mPlaybackState = state;
        for (MediaController controller : SnapshotControllers()) {
            controller.dispatchPlaybackStateChanged(state);
        }
    }

    public MediaMetadata getMetadata() {
        return mMetadata;
    }

    public PlaybackState getPlaybackState() {
        return mPlaybackState;
    }

    public Token getSessionToken() {
        return mToken;
    }

    public void setFlags(int flags) {
    }

    public void setSessionActivity(android.app.PendingIntent intent) {
    }

    public void release() {
        mActive = false;
        mCallback = null;
        mControllers.clear();
    }

    void AddController(MediaController controller) {
        if (controller != null && !mControllers.contains(controller)) {
            mControllers.add(controller);
        }
    }

    void RemoveController(MediaController controller) {
        mControllers.remove(controller);
    }

    private List<MediaController> SnapshotControllers() {
        return new ArrayList<MediaController>(mControllers);
    }

    Callback GetCallback() {
        return mCallback;
    }

    /** Base callback for session transport events. */
    public static abstract class Callback {
        public void onPlay() {
        }

        public void onPause() {
        }

        public void onStop() {
        }

        public void onSeekTo(long pos) {
        }

        public void onCustomAction(String action, Bundle extras) {
        }

        public void onSkipToNext() {
        }

        public void onSkipToPrevious() {
        }

        public void onFastForward() {
        }

        public void onRewind() {
        }
    }

    /** Queue entry referenced by media session callbacks. */
    public static final class QueueItem {
        public static final long UNKNOWN_ID = -1;

        public int getQueueId() {
            return 0;
        }
    }

    /** Opaque session identifier handed to controllers. */
    public static final class Token {
        private final MediaSession mSession;

        Token(MediaSession session) {
            mSession = session;
        }

        MediaSession GetSession() {
            return mSession;
        }
    }
}