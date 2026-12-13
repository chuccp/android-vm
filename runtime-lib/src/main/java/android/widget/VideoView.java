package android.widget;

import android.content.Context;
import android.util.AttributeSet;
/**
 * Guest 侧 android.widget.VideoView（lib owner）。
 *
 * <p>只为让真实布局 inflate 出与直装一致的视图树：测量/布局复用
 * {@link FrameLayout} 的既有语义，绘制仍由宿主按场景节点完成。
 */
public class VideoView extends FrameLayout {

    public VideoView(Context context) {
        super(context);
    }

    public VideoView(Context context, AttributeSet attrs) {
        super(context, attrs);
    }

    public VideoView(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
    }

    public VideoView(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
    }

    private String mVideoPath;
    private boolean mPlaying;
    private int mPosition;

    /** AOSP 同形：媒体控制面（真实解码/渲染由宿主视频通道承接）。 */
    public void setVideoPath(String path) {
        mVideoPath = path;
    }

    public void setVideoURI(android.net.Uri uri) {
        mVideoPath = uri == null ? null : uri.toString();
    }

    public String getVideoPath() {
        return mVideoPath;
    }

    public void start() {
        mPlaying = true;
    }

    public void pause() {
        mPlaying = false;
    }

    public void stopPlayback() {
        mPlaying = false;
    }

    public void suspend() {
        mPlaying = false;
    }

    public void resume() {
        mPlaying = true;
    }

    public boolean isPlaying() {
        return mPlaying;
    }

    public int getDuration() {
        return 0;
    }

    public int getCurrentPosition() {
        return mPosition;
    }

    public void seekTo(int msec) {
        mPosition = msec;
    }

    public void setMediaController(Object controller) {
    }

    public void setOnPreparedListener(Object listener) {
    }

    public void setOnCompletionListener(Object listener) {
    }

    public void setOnErrorListener(Object listener) {
    }

    public void setOnInfoListener(Object listener) {
    }
}
