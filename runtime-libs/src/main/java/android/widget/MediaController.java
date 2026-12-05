package android.widget;

import android.content.Context;
import android.os.Handler;
import android.os.Looper;
import android.util.AttributeSet;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;

/** Media transport controls bound to a MediaPlayerControl implementation. */
public class MediaController extends FrameLayout {
    public interface MediaPlayerControl {
        void start();
        void pause();
        int getDuration();
        int getCurrentPosition();
        void seekTo(int pos);
        boolean isPlaying();
        int getBufferPercentage();
        boolean canPause();
        boolean canSeekBackward();
        boolean canSeekForward();
        int getAudioSessionId();
    }

    private final Handler handler = new Handler(Looper.getMainLooper());
    private final TextView time;
    private final SeekBar progress;
    private final Button play;
    private final Button prev;
    private final Button next;
    private MediaPlayerControl player;
    private boolean showing;
    private boolean enabled = true;
    private View anchorView;

    private final Runnable update = new Runnable() {
        @Override public void run() {
            if (player != null && showing) {
                int duration = Math.max(1, player.getDuration());
                int position = Math.max(0, Math.min(duration, player.getCurrentPosition()));
                progress.setMax(duration);
                progress.setProgress(position);
                time.setText(format(position) + " / " + format(duration));
                play.setText(player.isPlaying() ? "Pause" : "Play");
                handler.postDelayed(this, 1000L);
            }
        }
    };

    public MediaController(Context context) { this(context, null); }
    public MediaController(Context context, AttributeSet attrs) {
        super(context, attrs);
        time = new TextView(context);
        progress = new SeekBar(context);
        play = new Button(context);
        prev = new Button(context);
        next = new Button(context);
        prev.setText("Prev");
        next.setText("Next");
        addView(prev);
        addView(play);
        addView(next);
        addView(progress);
        addView(time);
        play.setOnClickListener(new OnClickListener() {
            @Override public void onClick(View v) {
                if (player == null) return;
                if (player.isPlaying()) player.pause(); else player.start();
            }
        });
        progress.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override public void onProgressChanged(SeekBar seekBar, int value, boolean fromUser) {
                if (fromUser && player != null) player.seekTo(value);
            }
            @Override public void onStartTrackingTouch(SeekBar seekBar) { }
            @Override public void onStopTrackingTouch(SeekBar seekBar) { }
        });
        setVisibility(GONE);
    }

    public MediaController(Context context, boolean useFullscreen) { this(context); }
    public void setMediaPlayer(MediaPlayerControl player) { this.player = player; update.run(); }
    public void setAnchorView(View view) {
        anchorView = view;
        if (view != null) view.addOnLayoutChangeListener(
                new View.OnLayoutChangeListener() {
                    @Override public void onLayoutChange(View v, int left, int top, int right,
                            int bottom, int oldLeft, int oldTop, int oldRight, int oldBottom) {
                        if (showing) requestLayout();
                    }
                });
    }
    public void setPrevNextListeners(View.OnClickListener previous, View.OnClickListener following) {
        prev.setOnClickListener(previous);
        next.setOnClickListener(following);
    }
    public boolean isShowing() { return showing; }
    public void show() { show(0); }
    public void show(int timeout) {
        showing = true;
        setVisibility(VISIBLE);
        if (anchorView != null) bringToFront();
        handler.removeCallbacks(update);
        handler.post(update);
        if (timeout > 0) handler.postDelayed(new Runnable() {
            @Override public void run() { hide(); }
        }, timeout);
    }
    public void hide() {
        showing = false;
        setVisibility(GONE);
        handler.removeCallbacks(update);
    }
    @Override public void setEnabled(boolean enabled) {
        this.enabled = enabled;
        play.setEnabled(enabled);
        progress.setEnabled(enabled);
        prev.setEnabled(enabled);
        next.setEnabled(enabled);
    }
    public void onFinishInflate() {
        if (getChildCount() == 0) {
            setVisibility(GONE);
        }
    }
    public boolean dispatchKeyEvent(KeyEvent event) { return super.dispatchKeyEvent(event); }
    public boolean onTouchEvent(MotionEvent event) {
        if (event.getActionMasked() == MotionEvent.ACTION_DOWN) show(3000);
        return true;
    }
    public boolean onTrackballEvent(MotionEvent event) {
        if (player == null || event.getY() == 0f) return false;
        int delta = event.getY() > 0 ? -1000 : 1000;
        player.seekTo(Math.max(0, Math.min(player.getDuration(),
                player.getCurrentPosition() + delta)));
        show(3000);
        return true;
    }
    public CharSequence getAccessibilityClassName() { return MediaController.class.getName(); }

    private static String format(int millis) {
        int total = Math.max(0, millis / 1000);
        return String.format(java.util.Locale.US, "%d:%02d", total / 60, total % 60);
    }
}
