package android.view;

import android.graphics.Rect;
import android.os.CancellationSignal;

import java.util.function.Consumer;

/** Callback implemented by scrollable views that support scroll capture. */
public interface ScrollCaptureCallback {
    void onScrollCaptureSearch(CancellationSignal signal, Consumer<Rect> onReady);
    void onScrollCaptureStart(ScrollCaptureSession session, CancellationSignal signal,
                              Runnable onReady);
    void onScrollCaptureImageRequest(ScrollCaptureSession session, CancellationSignal signal,
                                     Rect captureArea, Consumer<Rect> onComplete);
    void onScrollCaptureEnd(Runnable onReady);
}
