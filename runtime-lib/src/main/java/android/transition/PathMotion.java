package android.transition;

import android.graphics.Path;

/** Base class for transition path motions. */
public abstract class PathMotion {
    public abstract Path getPath(float startX, float startY, float endX, float endY);
}
