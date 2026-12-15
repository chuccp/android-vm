package android.transition;

import android.graphics.Path;

/** A transition path motion that follows a transformed pattern path. */
public class PatternPathMotion extends PathMotion {
    private Path mPatternPath;

    public PatternPathMotion() {
        mPatternPath = new Path();
    }

    public PatternPathMotion(Path patternPath) {
        mPatternPath = patternPath;
    }

    public Path getPatternPath() {
        return mPatternPath;
    }

    public void setPatternPath(Path patternPath) {
        mPatternPath = patternPath;
    }

    @Override
    public Path getPath(float startX, float startY, float endX, float endY) {
        Path path = new Path();
        path.moveTo(startX, startY);
        path.lineTo(endX, endY);
        return path;
    }
}
