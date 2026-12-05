package android.view;

import android.graphics.Rect;
import android.graphics.Region;
import android.window.InputTransferToken;

import java.util.concurrent.Executor;

/** Surface-control attached to a view hierarchy. */
public interface AttachedSurfaceControl {
    interface OnBufferTransformHintChangedListener {
        void onBufferTransformHintChanged(int transformHint);
    }

    default void addOnBufferTransformHintChangedListener(
            OnBufferTransformHintChangedListener listener) { }
    boolean applyTransactionOnDraw(SurfaceControl.Transaction transaction);
    SurfaceControl.Transaction buildReparentTransaction(SurfaceControl child);
    default SurfaceControl createMirror() { return null; }
    default int getBufferTransformHint() { return SurfaceControl.BUFFER_TRANSFORM_IDENTITY; }
    default InputTransferToken getInputTransferToken() { return null; }
    default SurfaceControl.OnJankDataListenerRegistration registerOnJankDataListener(
            Executor executor, SurfaceControl.OnJankDataListener listener) {
        return new SurfaceControl.OnJankDataListenerRegistration();
    }
    default void removeOnBufferTransformHintChangedListener(
            OnBufferTransformHintChangedListener listener) { }
    default void setChildBoundingInsets(Rect insets) { }
    default void setTouchableRegion(Region region) { }
}
