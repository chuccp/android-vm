package android.transition;

import android.graphics.Path;

/** Supplies motion paths between two coordinates. */
public abstract class PathMotion {
    public abstract Path getPath(float startX, float startY, float endX, float endY);
}
