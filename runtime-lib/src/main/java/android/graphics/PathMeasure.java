package android.graphics;

import java.util.ArrayList;

/** Guest path measurement over flattened path contours. */
public class PathMeasure {
    private ArrayList<PathGeometry.Contour> mContours =
            new ArrayList<PathGeometry.Contour>();
    private int mContourIndex;

    public PathMeasure() {
    }

    public PathMeasure(Path path, boolean forceClosed) {
        setPath(path, forceClosed);
    }

    public void setPath(Path path, boolean forceClosed) {
        mContours = PathGeometry.flatten(path, 0.25f);
        mContourIndex = 0;
    }

    public float getLength() {
        PathGeometry.Contour contour = current();
        return contour == null ? 0f : contourLength(contour);
    }

    public boolean nextContour() {
        if (mContourIndex + 1 < mContours.size()) {
            mContourIndex++;
            return true;
        }
        return false;
    }

    public boolean isClosed() {
        PathGeometry.Contour contour = current();
        return contour != null && contour.closed;
    }

    public boolean getPosTan(float distance, float[] pos, float[] tan) {
        PathGeometry.Contour contour = current();
        if (contour == null || contour.points.size() < 2) return false;
        float length = contourLength(contour);
        float target = Math.max(0f, Math.min(distance, length));
        float walked = 0f;
        for (int i = 0; i + 3 < contour.points.size(); i += 2) {
            float x0 = contour.points.get(i);
            float y0 = contour.points.get(i + 1);
            float x1 = contour.points.get(i + 2);
            float y1 = contour.points.get(i + 3);
            float dx = x1 - x0;
            float dy = y1 - y0;
            float segment = (float) Math.sqrt(dx * dx + dy * dy);
            if (segment <= 0f) continue;
            if (target <= walked + segment || i + 5 >= contour.points.size()) {
                float fraction = Math.max(0f, Math.min(1f, (target - walked) / segment));
                if (pos != null && pos.length >= 2) {
                    pos[0] = x0 + dx * fraction;
                    pos[1] = y0 + dy * fraction;
                }
                if (tan != null && tan.length >= 2) {
                    tan[0] = dx / segment;
                    tan[1] = dy / segment;
                }
                return true;
            }
            walked += segment;
        }
        return false;
    }

    public boolean getSegment(float startD, float stopD, Path dst,
                              boolean startWithMoveTo) {
        PathGeometry.Contour contour = current();
        if (dst == null || contour == null || contour.points.size() < 4) return false;
        float length = contourLength(contour);
        float start = Math.max(0f, Math.min(startD, length));
        float stop = Math.max(0f, Math.min(stopD, length));
        if (stop <= start) return true;
        boolean started = false;
        float walked = 0f;
        for (int i = 0; i + 3 < contour.points.size(); i += 2) {
            float x0 = contour.points.get(i);
            float y0 = contour.points.get(i + 1);
            float x1 = contour.points.get(i + 2);
            float y1 = contour.points.get(i + 3);
            float dx = x1 - x0;
            float dy = y1 - y0;
            float segment = (float) Math.sqrt(dx * dx + dy * dy);
            if (segment <= 0f) continue;
            float segStart = walked;
            float segEnd = walked + segment;
            walked = segEnd;
            if (segEnd < start || segStart > stop) continue;
            float from = Math.max(0f, (start - segStart) / segment);
            float to = Math.min(1f, (stop - segStart) / segment);
            if (to < from) continue;
            float sx = x0 + dx * from;
            float sy = y0 + dy * from;
            float ex = x0 + dx * to;
            float ey = y0 + dy * to;
            if (!started) {
                if (startWithMoveTo) dst.moveTo(sx, sy);
                started = true;
            }
            dst.lineTo(ex, ey);
        }
        return true;
    }

    private PathGeometry.Contour current() {
        return mContourIndex >= 0 && mContourIndex < mContours.size()
                ? mContours.get(mContourIndex) : null;
    }

    private static float contourLength(PathGeometry.Contour contour) {
        float total = 0f;
        for (int i = 0; i + 3 < contour.points.size(); i += 2) {
            float dx = contour.points.get(i + 2) - contour.points.get(i);
            float dy = contour.points.get(i + 3) - contour.points.get(i + 1);
            total += (float) Math.sqrt(dx * dx + dy * dy);
        }
        return total;
    }
}
