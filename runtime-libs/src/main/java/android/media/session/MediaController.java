package android.media.session;

import android.content.Context;
import android.media.MediaMetadata;
import android.media.Rating;
import android.os.Bundle;

import java.util.List;

/** Controller connected to a same-process MediaSession token. */
public final class MediaController {
    public abstract static class Callback {
        public void onPlaybackStateChanged(PlaybackState state) {}
        public void onMetadataChanged(MediaMetadata metadata) {}
        public void onSessionDestroyed() {}
    }

    public static final class PlaybackInfo {
        private final int mPlaybackType;
        private final int mVolumeControl;
        private final int mMaxVolume;

        public PlaybackInfo(int playbackType, int volumeControl, int maxVolume) {
            mPlaybackType = playbackType;
            mVolumeControl = volumeControl;
            mMaxVolume = maxVolume;
        }

        public int getPlaybackType() {
            return mPlaybackType;
        }

        public int getVolumeControl() {
            return mVolumeControl;
        }

        public int getMaxVolume() {
            return mMaxVolume;
        }
    }

    public final class TransportControls {
        public void play() {
            session.play();
        }

        public void pause() {
            session.pause();
        }

        public void stop() {
            session.stop();
        }

        public void seekTo(long position) {
            session.seekTo(position);
        }

        public void skipToNext() {
            session.skipToNext();
        }

        public void skipToPrevious() {
            session.skipToPrevious();
        }

        public void fastForward() {
            session.fastForward();
        }

        public void rewind() {
            session.rewind();
        }

        public void setRating(Rating rating) {
            session.setRating(rating);
        }

        public void sendCustomAction(String action, Bundle extras) {
            session.sendCustomAction(action, extras);
        }

        public void playFromMediaId(String mediaId, Bundle extras) {
            session.playFromMediaId(mediaId, extras);
        }
    }

    private final MediaSession session;
    private final TransportControls mTransportControls = new TransportControls();

    public MediaController(Context context, MediaSession.Token token) {
        if (token == null || token.session == null) {
            throw new IllegalArgumentException("token is null");
        }
        session = token.session;
    }

    MediaController(MediaSession session, Void unused) {
        this.session = session;
    }

    public TransportControls getTransportControls() {
        return mTransportControls;
    }

    public PlaybackState getPlaybackState() {
        return session.getPlaybackState();
    }

    public MediaMetadata getMetadata() {
        return session.getMetadata();
    }

    public List<MediaSession.QueueItem> getQueue() {
        return session.getQueue();
    }

    public CharSequence getQueueTitle() {
        return session.getQueueTitle();
    }

    public MediaSession.Token getSessionToken() {
        return session.getSessionToken();
    }

    public android.app.PendingIntent getSessionActivity() {
        return session.getSessionActivity();
    }

    public int getFlags() {
        return session.getFlags();
    }

    public PlaybackInfo getPlaybackInfo() {
        return new PlaybackInfo(0, 0, 0);
    }

    public void registerCallback(Callback callback) {
        session.registerControllerCallback(callback);
    }

    public void registerCallback(Callback callback,
                                 android.os.Handler handler) {
        registerCallback(callback);
    }

    public void unregisterCallback(Callback callback) {
        session.unregisterControllerCallback(callback);
    }

    public void sendCommand(String command, Bundle args,
                            android.os.ResultReceiver resultReceiver) {
        session.sendCustomAction(command, args);
    }
}
