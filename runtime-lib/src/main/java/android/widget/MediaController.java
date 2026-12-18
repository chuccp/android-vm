package android.widget;

/**
 * Guest 侧 android.widget.MediaController（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class MediaController extends android.widget.FrameLayout {

    public MediaController(android.content.Context a0, android.util.AttributeSet a1) {
        super(a0);
    }

    public MediaController(android.content.Context a0, boolean a1) {
        super(a0);
    }

    public MediaController(android.content.Context a0) {
        super(a0);
    }

    public void onFinishInflate() {
    }

    public void setMediaPlayer(android.widget.MediaController.MediaPlayerControl a0) {
    }

    public void setAnchorView(android.view.View a0) {
    }

    public void show() {
    }

    public void show(int a0) {
    }

    public boolean isShowing() {
        return false;
    }

    public void hide() {
    }

    public boolean onTouchEvent(android.view.MotionEvent a0) {
        return false;
    }

    public boolean onTrackballEvent(android.view.MotionEvent a0) {
        return false;
    }

    public boolean dispatchKeyEvent(android.view.KeyEvent a0) {
        return false;
    }

    public void setEnabled(boolean a0) {
    }

    public java.lang.CharSequence getAccessibilityClassName() {
        return null;
    }

    public void setPrevNextListeners(android.view.View.OnClickListener a0, android.view.View.OnClickListener a1) {
    }

    public interface MediaPlayerControl {

        default void start() {
        }

        default void pause() {
        }

        default int getDuration() {
            return 0;
        }

        default int getCurrentPosition() {
            return 0;
        }

        default void seekTo(int a0) {
        }

        default boolean isPlaying() {
            return false;
        }

        default int getBufferPercentage() {
            return 0;
        }

        default boolean canPause() {
            return false;
        }

        default boolean canSeekBackward() {
            return false;
        }

        default boolean canSeekForward() {
            return false;
        }

        default int getAudioSessionId() {
            return 0;
        }
    }
}
