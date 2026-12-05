package android.view.animation;

import android.animation.TimeInterpolator;
import android.graphics.Path;
import android.graphics.PathGeometry;

import java.util.ArrayList;

/** Cubic/path based interpolator with monotonic x lookup. */
public class PathInterpolator implements TimeInterpolator {
    private final float[] mX;
    private final float[] mY;

    public PathInterpolator(float controlX1, float controlY1,
                            float controlX2, float controlY2) {
        int count = 129;
        mX = new float[count];
        mY = new float[count];
        for (int i = 0; i < count; i++) {
            float t = i / (float) (count - 1);
            float u = 1f - t;
            mX[i] = 3f * u * u * t * controlX1
                    + 3f * u * t * t * controlX2 + t * t * t;
            mY[i] = 3f * u * u * t * controlY1
                    + 3f * u * t * t * controlY2 + t * t * t;
        }
        ensureEndpoints();
    }

    public PathInterpolator(Path path) {
        ArrayList<PathGeometry.Contour> contours = PathGeometry.flatten(path, 0.1f);
        ArrayList<Float> xs = new ArrayList<Float>();
        ArrayList<Float> ys = new ArrayList<Float>();
        if (!contours.isEmpty()) {
            ArrayList<Float> points = contours.get(0).points;
            for (int i = 0; i + 1 < points.size(); i += 2) {
                float x = points.get(i);
                float y = points.get(i + 1);
                if (xs.isEmpty() || x > xs.get(xs.size() - 1) + 0.00001f) {
                    xs.add(x);
                    ys.add(y);
                }
            }
        }
        if (xs.isEmpty()) {
            xs.add(0f);
            ys.add(0f);
            xs.add(1f);
            ys.add(1f);
        }
        mX = toArray(xs);
        mY = toArray(ys);
        ensureEndpoints();
    }

    public PathInterpolator(float controlX, float controlY) {
        this(controlX, controlY, controlX, controlY);
    }

    @Override
    public float getInterpolation(float input) {
        if (input <= 0f) return 0f;
        if (input >= 1f) return 1f;
        int low = 0;
        int high = mX.length - 1;
        while (low + 1 < high) {
            int mid = (low + high) >>> 1;
            if (mX[mid] <= input) low = mid;
            else high = mid;
        }
        float span = mX[high] - mX[low];
        float fraction = span <= 0f ? 0f : (input - mX[low]) / span;
        return mY[low] + (mY[high] - mY[low]) * fraction;
    }

    private void ensureEndpoints() {
        if (mX.length == 0) return;
        mX[0] = Math.max(0f, mX[0]);
        mY[0] = Math.max(0f, mY[0]);
        mX[mX.length - 1] = Math.min(1f, mX[mX.length - 1]);
        mY[mY.length - 1] = Math.min(1f, mY[mY.length - 1]);
    }

    private static float[] toArray(ArrayList<Float> values) {
        float[] result = new float[values.size()];
        for (int i = 0; i < values.size(); i++) result[i] = values.get(i);
        return result;
    }
}
