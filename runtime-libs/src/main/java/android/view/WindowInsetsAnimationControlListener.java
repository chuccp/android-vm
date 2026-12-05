package android.view;

/** Completion callbacks for a window-insets animation request. */
public interface WindowInsetsAnimationControlListener {
    void onReady(WindowInsetsAnimationController controller, int types);
    void onFinished(WindowInsetsAnimationController controller);
    void onCancelled(WindowInsetsAnimationController controller);
}
