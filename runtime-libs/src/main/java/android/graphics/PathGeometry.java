package android.graphics;

import java.util.ArrayList;

/** Flattens Path curves into drawable/measurable polylines. */
public final class PathGeometry {
    public static final class Contour {
        public final ArrayList<Float> points = new ArrayList<Float>();
        public boolean closed;
    }

    private PathGeometry() {
    }

    public static ArrayList<Contour> flatten(Path path, float tolerance) {
        ArrayList<Contour> contours = new ArrayList<Contour>();
        if (path == null) return contours;
        float tol = Math.max(0.05f, tolerance);
        Contour contour = null;
        float startX = 0;
        float startY = 0;
        float lastX = 0;
        float lastY = 0;
        ArrayList<float[]> ops = path.ops();
        for (int i = 0; i < ops.size(); i++) {
            float[] op = ops.get(i);
            int type = (int) op[0];
            if (type == 0) {
                if (contour != null && contour.points.size() >= 2) contours.add(contour);
                contour = new Contour();
                startX = lastX = op[1];
                startY = lastY = op[2];
                addPoint(contour, lastX, lastY);
            } else if (type == 1) {
                if (contour == null) {
                    contour = new Contour();
                    addPoint(contour, lastX, lastY);
                }
                lastX = op[1];
                lastY = op[2];
                addPoint(contour, lastX, lastY);
            } else if (type == 2) {
                if (contour == null) {
                    contour = new Contour();
                    addPoint(contour, lastX, lastY);
                }
                int steps = quadSteps(lastX, lastY, op[1], op[2], op[3], op[4], tol);
                for (int s = 1; s <= steps; s++) {
                    float t = s / (float) steps;
                    float u = 1f - t;
                    float x = u * u * lastX + 2f * u * t * op[1] + t * t * op[3];
                    float y = u * u * lastY + 2f * u * t * op[2] + t * t * op[4];
                    addPoint(contour, x, y);
                }
                lastX = op[3];
                lastY = op[4];
            } else if (type == 3) {
                if (contour == null) {
                    contour = new Contour();
                    addPoint(contour, lastX, lastY);
                }
                int steps = cubicSteps(lastX, lastY, op[1], op[2], op[3], op[4],
                        op[5], op[6], tol);
                for (int s = 1; s <= steps; s++) {
                    float t = s / (float) steps;
                    float u = 1f - t;
                    float uu = u * u;
                    float tt = t * t;
                    float x = uu * u * lastX + 3f * uu * t * op[1]
                            + 3f * u * tt * op[3] + tt * t * op[5];
                    float y = uu * u * lastY + 3f * uu * t * op[2]
                            + 3f * u * tt * op[4] + tt * t * op[6];
                    addPoint(contour, x, y);
                }
                lastX = op[5];
                lastY = op[6];
            } else if (type == 4 && contour != null) {
                addPoint(contour, startX, startY);
                contour.closed = true;
                contours.add(contour);
                contour = null;
                lastX = startX;
                lastY = startY;
            }
        }
        if (contour != null && contour.points.size() >= 2) contours.add(contour);
        return contours;
    }

    private static void addPoint(Contour contour, float x, float y) {
        int n = contour.points.size();
        if (n >= 2 && Math.abs(contour.points.get(n - 2) - x) < 0.0001f
                && Math.abs(contour.points.get(n - 1) - y) < 0.0001f) {
            return;
        }
        contour.points.add(x);
        contour.points.add(y);
    }

    private static int quadSteps(float x0, float y0, float x1, float y1,
                                 float x2, float y2, float tolerance) {
        float length = distance(x0, y0, x1, y1) + distance(x1, y1, x2, y2);
        return Math.max(4, Math.min(96, (int) Math.ceil(length / Math.max(2f, tolerance * 12f))));
    }

    private static int cubicSteps(float x0, float y0, float x1, float y1,
                                  float x2, float y2, float x3, float y3,
                                  float tolerance) {
        float length = distance(x0, y0, x1, y1) + distance(x1, y1, x2, y2)
                + distance(x2, y2, x3, y3);
        return Math.max(6, Math.min(128,
                (int) Math.ceil(length / Math.max(2f, tolerance * 12f))));
    }

    static float distance(float x0, float y0, float x1, float y1) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }
}
