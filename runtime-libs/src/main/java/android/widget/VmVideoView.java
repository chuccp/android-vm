package android.widget;

/** Host video bridge. */
public final class VmVideoView {
    private VmVideoView() {
    }

    public static native void start(VideoView view);
    public static native void stop(VideoView view);
    public static native void pause(VideoView view);
    public static native void seekTo(VideoView view, int position);
}
