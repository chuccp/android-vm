package android.media;

import android.content.Context;

/**
 * Guest 侧 android.media.MediaPlayer（lib owner，最小面）。
 *
 * <p>播放状态机（idle/prepared/started/paused/stopped）与监听器登记；
 * 真实解码与输出由宿主媒体通道承接，这里只保证构造/调用链不断。
 */
public class MediaPlayer {

    public interface OnPreparedListener {
        void onPrepared(MediaPlayer mp);
    }

    public interface OnCompletionListener {
        void onCompletion(MediaPlayer mp);
    }

    public interface OnErrorListener {
        boolean onError(MediaPlayer mp, int what, int extra);
    }

    public interface OnInfoListener {
        boolean onInfo(MediaPlayer mp, int what, int extra);
    }

    public static final int MEDIA_INFO_UNKNOWN = 1;
    public static final int MEDIA_ERROR_UNKNOWN = 1;

    private boolean mPrepared;
    private boolean mPlaying;
    private boolean mLooping;
    private String mDataSource;
    private int mDurationMs;
    private int mPositionMs;

    private OnPreparedListener mOnPreparedListener;
    private OnCompletionListener mOnCompletionListener;
    private OnErrorListener mOnErrorListener;

    public MediaPlayer() {
    }

    public static MediaPlayer create(Context context, int resId) {
        MediaPlayer player = new MediaPlayer();
        player.mPrepared = true;
        return player;
    }

    public static MediaPlayer create(Context context, android.net.Uri uri) {
        MediaPlayer player = new MediaPlayer();
        return player;
    }

    public void setDataSource(String path) {
        mDataSource = path;
    }

    public void setDataSource(Context context, android.net.Uri uri) {
        mDataSource = uri == null ? null : uri.toString();
    }

    public String getDataSourcePath() {
        return mDataSource;
    }

    public void prepare() {
        mPrepared = true;
    }

    public void prepareAsync() {
        mPrepared = true;
        if (mOnPreparedListener != null) mOnPreparedListener.onPrepared(this);
    }

    public void start() {
        mPrepared = true;
        mPlaying = true;
    }

    public void pause() {
        mPlaying = false;
    }

    public void stop() {
        mPlaying = false;
        mPrepared = false;
    }

    public void release() {
        mPlaying = false;
        mPrepared = false;
    }

    public void reset() {
        mPlaying = false;
        mPrepared = false;
        mDataSource = null;
    }

    public boolean isPlaying() {
        return mPlaying;
    }

    public void setLooping(boolean looping) {
        mLooping = looping;
    }

    public boolean isLooping() {
        return mLooping;
    }

    public void seekTo(int msec) {
        mPositionMs = msec;
    }

    public int getCurrentPosition() {
        return mPositionMs;
    }

    public int getDuration() {
        return mDurationMs;
    }

    public void setVolume(float leftVolume, float rightVolume) {
    }

    public void setAudioStreamType(int streamType) {
    }

    private AudioDeviceInfo mPreferredDevice;

    /** AOSP 同形：首选输出设备（无真实路由时记录状态并返回是否接受）。 */
    public boolean setPreferredDevice(AudioDeviceInfo deviceInfo) {
        mPreferredDevice = deviceInfo;
        return true;
    }

    public AudioDeviceInfo getPreferredDevice() {
        return mPreferredDevice;
    }

    public AudioDeviceInfo getRoutedDevice() {
        return mPreferredDevice;
    }

    public void setOnPreparedListener(OnPreparedListener listener) {
        mOnPreparedListener = listener;
    }

    public void setOnCompletionListener(OnCompletionListener listener) {
        mOnCompletionListener = listener;
    }

    public void setOnErrorListener(OnErrorListener listener) {
        mOnErrorListener = listener;
    }

    public void setOnInfoListener(OnInfoListener listener) {
    }
}
