package android.view;

/** Receives input delivered to an embedded surface-control hierarchy. */
public interface SurfaceControlInputReceiver {
    boolean onInputEvent(InputEvent event);
}
