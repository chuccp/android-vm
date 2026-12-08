package android.widget;

import android.content.Context;
import android.net.Uri;
import android.view.View;

/** Guest video state mirrored to the host video bridge. */
public class VideoView extends View {
    String mVideoPath;
    int mVideoSeek;
    boolean mVideoPlaying;

    public VideoView(Context context) {
        super(context);
    }

    public void setVideoPath(String path) {
        mVideoPath = path;
    }

    public void setVideoURI(Uri uri) {
        mVideoPath = uri == null ? null : uri.toString();
    }

    public void start() {
        mVideoPlaying = true;
        VmVideoView.start(this);
    }

    public void stopPlayback() {
        mVideoPlaying = false;
        VmVideoView.stop(this);
    }

    public void pause() {
        mVideoPlaying = false;
        VmVideoView.pause(this);
    }

    public void stop() {
        stopPlayback();
    }

    public void seekTo(int position) {
        mVideoSeek = position;
        VmVideoView.seekTo(this, position);
    }

    public boolean isPlaying() {
        return mVideoPlaying;
    }
}
