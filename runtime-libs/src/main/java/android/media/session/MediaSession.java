package android.media.session;

import android.app.PendingIntent;
import android.content.Context;
import android.media.MediaMetadata;
import android.media.Rating;
import android.media.VolumeProvider;
import android.os.Bundle;
import android.os.Handler;

import java.util.ArrayList;
import java.util.List;

/** Same-process media session state and transport callback dispatcher. */
public final class MediaSession {
    public static final int FLAG_HANDLES_MEDIA_BUTTONS = 1;
    public static final int FLAG_HANDLES_TRANSPORT_CONTROLS = 2;

    public abstract static class Callback {
        public void onPlay() {}
        public void onPause() {}
        public void onStop() {}
        public void onSeekTo(long position) {}
        public void onSkipToNext() {}
        public void onSkipToPrevious() {}
        public void onFastForward() {}
        public void onRewind() {}
        public void onSetRating(Rating rating) {}
        public void onCustomAction(String action, Bundle extras) {}
        public void onPlayFromMediaId(String mediaId, Bundle extras) {}
    }

    static final class Token {
        final MediaSession session;

        Token(MediaSession session) {
            this.session = session;
        }
    }

    public static final class QueueItem {
        private final MediaMetadata mMetadata;
        private final long mId;

        public QueueItem(MediaMetadata metadata, long id) {
            if (metadata == null) throw new IllegalArgumentException("metadata is null");
            mMetadata = metadata;
            mId = id;
        }

        public MediaMetadata getMetadata() {
            return mMetadata;
        }

        public long getQueueId() {
            return mId;
        }
    }

    private final String mTag;
    private final Callback mEmptyCallback = new Callback() {};
    private final List<MediaController.Callback> mControllerCallbacks = new ArrayList<>();
    private Callback mCallback = mEmptyCallback;
    private PlaybackState mPlaybackState;
    private MediaMetadata mMetadata;
    private List<QueueItem> mQueue = new ArrayList<>();
    private CharSequence mQueueTitle;
    private PendingIntent mSessionActivity;
    private int mFlags;
    private boolean mActive;
    private boolean mReleased;

    public MediaSession(Context context, String tag) {
        if (context == null) throw new IllegalArgumentException("context is null");
        mTag = tag;
    }

    public void setCallback(Callback callback) {
        mCallback = callback != null ? callback : mEmptyCallback;
    }

    public void setCallback(Callback callback, Handler handler) {
        setCallback(callback);
    }

    public void setPlaybackState(PlaybackState state) {
        if (mReleased) return;
        mPlaybackState = state;
        for (MediaController.Callback callback :
                new ArrayList<>(mControllerCallbacks)) {
            callback.onPlaybackStateChanged(state);
        }
    }

    public PlaybackState getPlaybackState() {
        return mPlaybackState;
    }

    public void setMetadata(MediaMetadata metadata) {
        if (mReleased) return;
        mMetadata = metadata;
        for (MediaController.Callback callback :
                new ArrayList<>(mControllerCallbacks)) {
            callback.onMetadataChanged(metadata);
        }
    }

    public MediaMetadata getMetadata() {
        return mMetadata;
    }

    public void setQueue(List<QueueItem> queue) {
        mQueue = queue == null ? new ArrayList<>() : new ArrayList<>(queue);
    }

    public List<QueueItem> getQueue() {
        return new ArrayList<>(mQueue);
    }

    public void setQueueTitle(CharSequence title) {
        mQueueTitle = title;
    }

    public CharSequence getQueueTitle() {
        return mQueueTitle;
    }

    public void setSessionActivity(PendingIntent activity) {
        mSessionActivity = activity;
    }

    public PendingIntent getSessionActivity() {
        return mSessionActivity;
    }

    public void setFlags(int flags) {
        mFlags = flags;
    }

    public int getFlags() {
        return mFlags;
    }

    public void setActive(boolean active) {
        mActive = active;
    }

    public boolean isActive() {
        return mActive;
    }

    public Token getSessionToken() {
        return new Token(this);
    }

    public MediaController getController() {
        return new MediaController(this, null);
    }

    public void release() {
        if (mReleased) return;
        mReleased = true;
        for (MediaController.Callback callback :
                new ArrayList<>(mControllerCallbacks)) {
            callback.onSessionDestroyed();
        }
        mControllerCallbacks.clear();
        mCallback = mEmptyCallback;
    }

    public void setPlaybackToLocal(int stream) {}

    public void setPlaybackToRemote(VolumeProvider volumeProvider) {}

    public String getSessionTag() {
        return mTag;
    }

    void registerControllerCallback(MediaController.Callback callback) {
        if (callback != null && !mControllerCallbacks.contains(callback)) {
            mControllerCallbacks.add(callback);
        }
    }

    void unregisterControllerCallback(MediaController.Callback callback) {
        mControllerCallbacks.remove(callback);
    }

    void play() {
        mCallback.onPlay();
    }

    void pause() {
        mCallback.onPause();
    }

    void stop() {
        mCallback.onStop();
    }

    void seekTo(long position) {
        mCallback.onSeekTo(position);
    }

    void skipToNext() {
        mCallback.onSkipToNext();
    }

    void skipToPrevious() {
        mCallback.onSkipToPrevious();
    }

    void fastForward() {
        mCallback.onFastForward();
    }

    void rewind() {
        mCallback.onRewind();
    }

    void setRating(Rating rating) {
        mCallback.onSetRating(rating);
    }

    void sendCustomAction(String action, Bundle extras) {
        mCallback.onCustomAction(action, extras);
    }

    void playFromMediaId(String mediaId, Bundle extras) {
        mCallback.onPlayFromMediaId(mediaId, extras);
    }
}
