package android.graphics;

import com.dexvm.runtime.SkiaPath;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Planar polygon boolean operations over flattened Path contours. */
final class PathBoolean {
    private static final double EPSILON = 0.000001;

    private static final class Point {
        final double x;
        final double y;

        Point(double x, double y) {
            this.x = x;
            this.y = y;
        }
    }

    private static final class Segment {
        final Point a;
        final Point b;
        final boolean fromA;

        Segment(Point a, Point b, boolean fromA) {
            this.a = a;
            this.b = b;
            this.fromA = fromA;
        }
    }

    private static final class Edge {
        final Point a;
        final Point b;
        boolean used;

        Edge(Point a, Point b) {
            this.a = a;
            this.b = b;
        }
    }

    private PathBoolean() {
    }

    static Path combine(Path first, Path second, Path.Op operation) {
        if (operation == Path.Op.REPLACE) return new Path(second);
        try {
            float[] skiaResult = SkiaPath.op(first.getCommandData(), fillType(first),
                    second.getCommandData(), fillType(second), operation.ordinal());
            if (skiaResult != null && skiaResult.length > 0) {
                Path result = new Path();
                result.setCommandData(skiaResult);
                result.setFillType(Path.FillType.EVEN_ODD);
                return result;
            }
        } catch (Throwable ignored) {
            // Desktop/tests without a host Skia worker use the VM fallback below.
        }
        List<List<Point>> a = polygons(first);
        List<List<Point>> b = polygons(second);
        List<Segment> aSegments = segments(a, true);
        List<Segment> bSegments = segments(b, true);
        List<Segment> piecesA = splitAgainst(aSegments, bSegments);
        List<Segment> piecesB = splitAgainst(bSegments, aSegments);
        ArrayList<Edge> selected = new ArrayList<Edge>();
        boolean evenOddA = first.getFillType() == Path.FillType.EVEN_ODD
                || first.getFillType() == Path.FillType.INVERSE_EVEN_ODD;
        boolean evenOddB = second.getFillType() == Path.FillType.EVEN_ODD
                || second.getFillType() == Path.FillType.INVERSE_EVEN_ODD;
        for (Segment segment : piecesA) {
            Point mid = midpoint(segment.a, segment.b);
            boolean insideB = pointInside(mid, b, evenOddB);
            if (includeA(operation, insideB)) selected.add(new Edge(segment.a, segment.b));
        }
        for (Segment segment : piecesB) {
            Point mid = midpoint(segment.a, segment.b);
            boolean insideA = pointInside(mid, a, evenOddA);
            if (includeB(operation, insideA)) {
                if (operation == Path.Op.DIFFERENCE) {
                    selected.add(new Edge(segment.b, segment.a));
                } else {
                    selected.add(new Edge(segment.a, segment.b));
                }
            }
        }
        Path result = stitch(selected);
        result.setFillType(Path.FillType.EVEN_ODD);
        return result;
    }

    private static int fillType(Path path) {
        return path.getFillType() == Path.FillType.EVEN_ODD
                || path.getFillType() == Path.FillType.INVERSE_EVEN_ODD ? 1 : 0;
    }

    private static boolean includeA(Path.Op operation, boolean insideB) {
        if (operation == Path.Op.UNION || operation == Path.Op.XOR) return !insideB;
        if (operation == Path.Op.INTERSECT) return insideB;
        if (operation == Path.Op.DIFFERENCE) return !insideB;
        if (operation == Path.Op.REVERSE_DIFFERENCE) return insideB;
        return false;
    }

    private static boolean includeB(Path.Op operation, boolean insideA) {
        if (operation == Path.Op.UNION) return !insideA;
        if (operation == Path.Op.XOR) return !insideA;
        if (operation == Path.Op.INTERSECT) return insideA;
        if (operation == Path.Op.DIFFERENCE) return insideA;
        if (operation == Path.Op.REVERSE_DIFFERENCE) return !insideA;
        return false;
    }

    private static List<List<Point>> polygons(Path path) {
        ArrayList<List<Point>> polygons = new ArrayList<List<Point>>();
        ArrayList<PathGeometry.Contour> contours = PathGeometry.flatten(path, 0.2f);
        for (PathGeometry.Contour contour : contours) {
            ArrayList<Point> polygon = new ArrayList<Point>();
            for (int i = 0; i + 1 < contour.points.size(); i += 2) {
                polygon.add(new Point(contour.points.get(i), contour.points.get(i + 1)));
            }
            if (polygon.size() >= 3) polygons.add(polygon);
        }
        return polygons;
    }

    private static List<Segment> segments(List<List<Point>> polygons, boolean fromA) {
        ArrayList<Segment> segments = new ArrayList<Segment>();
        for (List<Point> polygon : polygons) {
            for (int i = 0; i < polygon.size(); i++) {
                Point a = polygon.get(i);
                Point b = polygon.get((i + 1) % polygon.size());
                if (!same(a, b)) segments.add(new Segment(a, b, fromA));
            }
        }
        return segments;
    }

    private static List<Segment> splitAgainst(List<Segment> source, List<Segment> other) {
        ArrayList<Segment> result = new ArrayList<Segment>();
        for (Segment segment : source) {
            ArrayList<Double> cuts = new ArrayList<Double>();
            cuts.add(0.0);
            cuts.add(1.0);
            for (Segment target : other) addIntersections(segment, target, cuts);
            cuts.sort(Double::compareTo);
            double previous = -1.0;
            for (double cut : cuts) {
                if (cut <= previous + EPSILON) continue;
                previous = cut;
            }
            for (int i = 1; i < cuts.size(); i++) {
                double t0 = cuts.get(i - 1);
                double t1 = cuts.get(i);
                if (t1 - t0 <= EPSILON) continue;
                Point p0 = pointAt(segment, t0);
                Point p1 = pointAt(segment, t1);
                if (!same(p0, p1)) result.add(new Segment(p0, p1, segment.fromA));
            }
        }
        return result;
    }

    private static void addIntersections(Segment a, Segment b, ArrayList<Double> cuts) {
        double rx = a.b.x - a.a.x;
        double ry = a.b.y - a.a.y;
        double sx = b.b.x - b.a.x;
        double sy = b.b.y - b.a.y;
        double denominator = cross(rx, ry, sx, sy);
        double qpx = b.a.x - a.a.x;
        double qpy = b.a.y - a.a.y;
        if (Math.abs(denominator) <= EPSILON) {
            if (Math.abs(cross(qpx, qpy, rx, ry)) > EPSILON) return;
            double rr = rx * rx + ry * ry;
            if (rr <= EPSILON) return;
            addProjection(b.a, a, cuts);
            addProjection(b.b, a, cuts);
            return;
        }
        double t = cross(qpx, qpy, sx, sy) / denominator;
        double u = cross(qpx, qpy, rx, ry) / denominator;
        if (t > EPSILON && t < 1.0 - EPSILON
                && u >= -EPSILON && u <= 1.0 + EPSILON) {
            cuts.add(t);
        }
    }

    private static void addProjection(Point point, Segment segment, ArrayList<Double> cuts) {
        double dx = segment.b.x - segment.a.x;
        double dy = segment.b.y - segment.a.y;
        double length2 = dx * dx + dy * dy;
        if (length2 <= EPSILON) return;
        double t = ((point.x - segment.a.x) * dx + (point.y - segment.a.y) * dy) / length2;
        if (t > EPSILON && t < 1.0 - EPSILON) cuts.add(t);
    }

    private static double cross(double ax, double ay, double bx, double by) {
        return ax * by - ay * bx;
    }

    private static Point pointAt(Segment segment, double t) {
        return new Point(segment.a.x + (segment.b.x - segment.a.x) * t,
                segment.a.y + (segment.b.y - segment.a.y) * t);
    }

    private static Point midpoint(Point a, Point b) {
        return new Point((a.x + b.x) * 0.5, (a.y + b.y) * 0.5);
    }

    private static boolean pointInside(Point point, List<List<Point>> polygons, boolean evenOdd) {
        int winding = 0;
        int crossings = 0;
        for (List<Point> polygon : polygons) {
            for (int i = 0; i < polygon.size(); i++) {
                Point a = polygon.get(i);
                Point b = polygon.get((i + 1) % polygon.size());
                if (onSegment(point, a, b)) return false;
                boolean upward = a.y <= point.y && b.y > point.y;
                boolean downward = a.y > point.y && b.y <= point.y;
                if (!upward && !downward) continue;
                double x = a.x + (point.y - a.y) * (b.x - a.x) / (b.y - a.y);
                if (x <= point.x) continue;
                crossings++;
                if (upward) winding++;
                else winding--;
            }
        }
        return evenOdd ? (crossings & 1) != 0 : winding != 0;
    }

    private static boolean onSegment(Point point, Point a, Point b) {
        if (Math.abs(cross(b.x - a.x, b.y - a.y,
                point.x - a.x, point.y - a.y)) > EPSILON) return false;
        return point.x >= Math.min(a.x, b.x) - EPSILON
                && point.x <= Math.max(a.x, b.x) + EPSILON
                && point.y >= Math.min(a.y, b.y) - EPSILON
                && point.y <= Math.max(a.y, b.y) + EPSILON;
    }

    private static Path stitch(List<Edge> edges) {
        Path result = new Path();
        if (edges.isEmpty()) return result;
        Map<String, ArrayList<Edge>> adjacency = new HashMap<String, ArrayList<Edge>>();
        for (Edge edge : edges) {
            addAdjacent(adjacency, key(edge.a), edge);
            addAdjacent(adjacency, key(edge.b), edge);
        }
        for (Edge seed : edges) {
            if (seed.used) continue;
            seed.used = true;
            ArrayList<Point> contour = new ArrayList<Point>();
            contour.add(seed.a);
            contour.add(seed.b);
            Point current = seed.b;
            String startKey = key(seed.a);
            while (contour.size() < 200000) {
                if (key(current).equals(startKey)) break;
                ArrayList<Edge> nearby = adjacency.get(key(current));
                Edge next = null;
                if (nearby != null) {
                    for (Edge candidate : nearby) {
                        if (!candidate.used) {
                            next = candidate;
                            break;
                        }
                    }
                }
                if (next == null) break;
                next.used = true;
                current = key(next.a).equals(key(current)) ? next.b : next.a;
                contour.add(current);
            }
            if (contour.size() < 3) continue;
            result.moveTo((float) contour.get(0).x, (float) contour.get(0).y);
            for (int i = 1; i < contour.size(); i++) {
                result.lineTo((float) contour.get(i).x, (float) contour.get(i).y);
            }
            result.close();
        }
        return result;
    }

    private static void addAdjacent(Map<String, ArrayList<Edge>> adjacency,
                                    String key, Edge edge) {
        ArrayList<Edge> edges = adjacency.get(key);
        if (edges == null) {
            edges = new ArrayList<Edge>();
            adjacency.put(key, edges);
        }
        edges.add(edge);
    }

    private static String key(Point point) {
        long x = Math.round(point.x * 1000.0);
        long y = Math.round(point.y * 1000.0);
        return x + ":" + y;
    }

    private static boolean same(Point a, Point b) {
        return Math.abs(a.x - b.x) <= EPSILON && Math.abs(a.y - b.y) <= EPSILON;
    }
}
