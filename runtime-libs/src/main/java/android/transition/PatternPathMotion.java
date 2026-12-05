package android.transition;

import android.graphics.Matrix;
import android.graphics.Path;

/** Repeats a normalized pattern path between arbitrary endpoints. */
public class PatternPathMotion extends PathMotion {
    private final Path mPatternPath = new Path();
    private final Matrix mTempMatrix = new Matrix();

    public PatternPathMotion() {
        mPatternPath.moveTo(0f, 0f);
        mPatternPath.lineTo(1f, 0f);
    }

    public PatternPathMotion(Path patternPath) {
        setPatternPath(patternPath);
    }

    public void setPatternPath(Path patternPath) {
        if (patternPath == null) return;
        mPatternPath.set(patternPath);
    }

    public Path getPatternPath() {
        return new Path(mPatternPath);
    }

    @Override
    public Path getPath(float startX, float startY, float endX, float endY) {
        float dx = endX - startX;
        float dy = endY - startY;
        float distance = (float) Math.sqrt(dx * dx + dy * dy);
        mTempMatrix.reset();
        if (distance > 0f) {
            mTempMatrix.setRotate((float) Math.toDegrees(Math.atan2(dy, dx)));
            mTempMatrix.postScale(distance, distance);
        } else {
            mTempMatrix.setScale(0f, 0f);
        }
        mTempMatrix.postTranslate(startX, startY);
        Path result = new Path();
        result.addPath(mPatternPath, mTempMatrix);
        return result;
    }
}
