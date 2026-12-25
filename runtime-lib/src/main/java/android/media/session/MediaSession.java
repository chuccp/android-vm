package android.media.session;

import android.content.Context;
import android.media.MediaDescription;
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
    private Queue mQueue;

    public MediaSession(Context context, String tag) {
        this(context, tag, null);
    }

    public MediaSession(Context context, String tag, Bundle sessionInfo) {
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

    public void setMediaButtonReceiver(android.app.PendingIntent receiver) {
    }

    public void setExtras(Bundle extras) {
    }

    public void sendSessionEvent(String event, Bundle extras) {
    }

    public void setQueueTitle(CharSequence title) {
    }

    public void setRatingType(int type) {
    }

    public void setPlaybackToLocal(android.media.AudioAttributes attributes) {
    }

    public void setPlaybackToRemote(android.media.VolumeProvider volumeProvider) {
    }

    public MediaSessionManager.RemoteUserInfo getCurrentControllerInfo() {
        return new MediaSessionManager.RemoteUserInfo("com.netease.cloudmusic",
                android.os.Process.myPid(), android.os.Process.myUid());
    }

    public void setQueue(List<QueueItem> queue) {
        mQueue = queue == null ? null : new Queue(queue);
    }

    public Queue getQueue() {
        return mQueue;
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

        private final MediaDescription mDescription;
        private final long mId;

        public QueueItem(MediaDescription description, long id) {
            mDescription = description;
            mId = id;
        }

        public MediaDescription getDescription() {
            return mDescription;
        }

        public long getQueueId() {
            return mId;
        }

        @Override
        public String toString() {
            return "MediaSession.QueueItem { Description=" + mDescription
                    + ", Id=" + mId + " }";
        }

        @Override
        public boolean equals(Object o) {
            if (this == o) return true;
            if (!(o instanceof QueueItem)) return false;
            QueueItem other = (QueueItem) o;
            return mId == other.mId && mDescription == other.mDescription;
        }

        @Override
        public int hashCode() {
            return (mDescription == null ? 0 : mDescription.hashCode())
                    ^ (int) (mId ^ (mId >>> 32));
        }
    }

    /** A queue of items, returned by getQueue(). */
    public static final class Queue {
        private final List<QueueItem> mItems;

        public Queue(List<QueueItem> items) {
            mItems = items == null ? new ArrayList<QueueItem>() : items;
        }

        public QueueItem getItemAt(int index) {
            return mItems.get(index);
        }

        public int getSize() {
            return mItems.size();
        }

        public boolean isEmpty() {
            return mItems.isEmpty();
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