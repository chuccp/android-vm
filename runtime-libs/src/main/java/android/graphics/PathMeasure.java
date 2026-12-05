package android.graphics;

import java.util.ArrayList;

/** Path length, position/tangent, matrix and segment queries. */
public class PathMeasure {
    private static final class Segment {
        float x0;
        float y0;
        float x1;
        float y1;
        float length;
        float cumulative;
        int contour;
    }

    private final ArrayList<Segment> mSegments = new ArrayList<Segment>();
    private final ArrayList<Integer> mContourStarts = new ArrayList<Integer>();
    private final ArrayList<Integer> mContourEnds = new ArrayList<Integer>();
    private final ArrayList<Float> mContourStartDistance = new ArrayList<Float>();
    private final ArrayList<Float> mContourLength = new ArrayList<Float>();
    private final ArrayList<Boolean> mContourClosed = new ArrayList<Boolean>();
    private int mCurrentContour;

    public PathMeasure() {
    }

    public PathMeasure(Path path, boolean forceClosed) {
        setPath(path, forceClosed);
    }

    public void setPath(Path path, boolean forceClosed) {
        mSegments.clear();
        mContourStarts.clear();
        mContourEnds.clear();
        mContourStartDistance.clear();
        mContourLength.clear();
        mContourClosed.clear();
        mCurrentContour = 0;
        ArrayList<PathGeometry.Contour> contours = PathGeometry.flatten(path, 0.25f);
        float cumulative = 0f;
        for (int c = 0; c < contours.size(); c++) {
            PathGeometry.Contour contour = contours.get(c);
            int start = mSegments.size();
            float contourStart = cumulative;
            float[] points = toArray(contour.points);
            for (int i = 0; i + 3 < points.length; i += 2) {
                float x0 = points[i];
                float y0 = points[i + 1];
                float x1 = points[i + 2];
                float y1 = points[i + 3];
                if (PathGeometry.distance(x0, y0, x1, y1) < 0.0001f) continue;
                Segment segment = new Segment();
                segment.x0 = x0;
                segment.y0 = y0;
                segment.x1 = x1;
                segment.y1 = y1;
                segment.length = PathGeometry.distance(x0, y0, x1, y1);
                segment.cumulative = cumulative;
                segment.contour = c;
                mSegments.add(segment);
                cumulative += segment.length;
                contourStart = start == mSegments.size() - 1
                        ? segment.cumulative : contourStart;
            }
            if (forceClosed && !contour.closed && points.length >= 4) {
                float x0 = points[points.length - 2];
                float y0 = points[points.length - 1];
                float x1 = points[0];
                float y1 = points[1];
                if (PathGeometry.distance(x0, y0, x1, y1) >= 0.0001f) {
                    Segment segment = new Segment();
                    segment.x0 = x0;
                    segment.y0 = y0;
                    segment.x1 = x1;
                    segment.y1 = y1;
                    segment.length = PathGeometry.distance(x0, y0, x1, y1);
                    segment.cumulative = cumulative;
                    segment.contour = c;
                    mSegments.add(segment);
                    cumulative += segment.length;
                }
            }
            mContourStarts.add(start);
            mContourEnds.add(mSegments.size());
            mContourStartDistance.add(contourStart);
            mContourLength.add(cumulative - contourStart);
            mContourClosed.add(forceClosed || contour.closed);
        }
    }

    public float getLength() {
        if (mCurrentContour < 0 || mCurrentContour >= mContourLength.size()) return 0f;
        return mContourLength.get(mCurrentContour);
    }

    public boolean getPosTan(float distance, float[] pos, float[] tan) {
        Segment segment = findSegment(distance);
        if (segment == null) return false;
        float local = distance - segment.cumulative;
        float fraction = segment.length <= 0f ? 0f : clamp(local / segment.length, 0f, 1f);
        float x = segment.x0 + (segment.x1 - segment.x0) * fraction;
        float y = segment.y0 + (segment.y1 - segment.y0) * fraction;
        if (pos != null && pos.length >= 2) {
            pos[0] = x;
            pos[1] = y;
        }
        if (tan != null && tan.length >= 2) {
            float dx = segment.x1 - segment.x0;
            float dy = segment.y1 - segment.y0;
            float length = segment.length;
            tan[0] = dx / length;
            tan[1] = dy / length;
        }
        return true;
    }

    public boolean getMatrix(float distance, Matrix matrix, int flags) {
        float[] pos = new float[2];
        float[] tan = new float[2];
        if (!getPosTan(distance, pos, tan) || matrix == null) return false;
        matrix.setRotate((float) Math.toDegrees(Math.atan2(tan[1], tan[0])));
        matrix.postTranslate(pos[0], pos[1]);
        return true;
    }

    public boolean getSegment(float startD, float stopD, Path dst, boolean startWithMoveTo) {
        if (dst == null) return false;
        if (mCurrentContour < 0 || mCurrentContour >= mContourStarts.size()) return false;
        int start = mContourStarts.get(mCurrentContour);
        int end = mContourEnds.get(mCurrentContour);
        float contourStart = mContourStartDistance.get(mCurrentContour);
        float contourEnd = contourStart + mContourLength.get(mCurrentContour);
        startD = clamp(startD, contourStart, contourEnd);
        stopD = clamp(stopD, contourStart, contourEnd);
        if (stopD < startD) {
            float temp = startD;
            startD = stopD;
            stopD = temp;
        }
        if (stopD - startD < 0.0001f) return false;
        boolean started = false;
        for (int i = start; i < end; i++) {
            Segment segment = mSegments.get(i);
            float segStart = segment.cumulative;
            float segEnd = segment.cumulative + segment.length;
            if (segEnd <= startD) continue;
            if (segStart >= stopD) break;
            float from = Math.max(startD, segStart);
            float to = Math.min(stopD, segEnd);
            float f0 = (from - segStart) / segment.length;
            float f1 = (to - segStart) / segment.length;
            float x0 = segment.x0 + (segment.x1 - segment.x0) * f0;
            float y0 = segment.y0 + (segment.y1 - segment.y0) * f0;
            float x1 = segment.x0 + (segment.x1 - segment.x0) * f1;
            float y1 = segment.y0 + (segment.y1 - segment.y0) * f1;
            if (!started) {
                if (startWithMoveTo) dst.moveTo(x0, y0);
                else dst.lineTo(x0, y0);
                started = true;
            }
            dst.lineTo(x1, y1);
        }
        return started;
    }

    public boolean nextContour() {
        if (mCurrentContour + 1 >= mContourStarts.size()) return false;
        mCurrentContour++;
        return true;
    }

    public boolean isClosed() {
        return mCurrentContour >= 0 && mCurrentContour < mContourClosed.size()
                && mContourClosed.get(mCurrentContour);
    }

    private Segment findSegment(float distance) {
        if (mCurrentContour < 0 || mCurrentContour >= mContourStarts.size()) return null;
        int start = mContourStarts.get(mCurrentContour);
        int end = mContourEnds.get(mCurrentContour);
        if (start >= end) return null;
        float contourStart = mContourStartDistance.get(mCurrentContour);
        float contourEnd = contourStart + mContourLength.get(mCurrentContour);
        float d = clamp(distance, contourStart, contourEnd);
        for (int i = start; i < end; i++) {
            Segment segment = mSegments.get(i);
            if (d <= segment.cumulative + segment.length) return segment;
        }
        return mSegments.get(end - 1);
    }

    private static float[] toArray(ArrayList<Float> values) {
        float[] result = new float[values.size()];
        for (int i = 0; i < values.size(); i++) result[i] = values.get(i);
        return result;
    }

    private static float clamp(float value, float low, float high) {
        return Math.max(low, Math.min(high, value));
    }

}
