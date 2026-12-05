package android.graphics;

import java.util.ArrayList;

/** Parser for the common SVG pathData command set. */
public final class PathParser {
    private PathParser() {
    }

    public static Path createPathFromPathData(String data) {
        if (data == null || data.isEmpty()) return new Path();
        ArrayList<String> tokens = tokenize(data);
        Path path = new Path();
        float cx = 0f;
        float cy = 0f;
        float startX = 0f;
        float startY = 0f;
        float cubicControlX = 0f;
        float cubicControlY = 0f;
        float quadControlX = 0f;
        float quadControlY = 0f;
        char command = 0;
        char previous = 0;
        int cursor = 0;
        while (cursor < tokens.size()) {
            String token = tokens.get(cursor);
            if (token.length() == 1 && Character.isLetter(token.charAt(0))) {
                command = token.charAt(0);
                cursor++;
            }
            if (command == 0) throw error("pathData must begin with a command");
            char upper = Character.toUpperCase(command);
            boolean relative = Character.isLowerCase(command);
            if (upper == 'Z') {
                path.close();
                cx = startX;
                cy = startY;
                previous = upper;
                continue;
            }
            boolean first = true;
            while (cursor < tokens.size() && !isCommand(tokens.get(cursor))) {
                if (upper == 'M' || upper == 'L') {
                    float x = number(tokens, cursor++);
                    float y = number(tokens, cursor++);
                    if (relative) {
                        x += cx;
                        y += cy;
                    }
                    if (upper == 'M' && first) {
                        path.moveTo(x, y);
                        startX = x;
                        startY = y;
                    } else {
                        path.lineTo(x, y);
                    }
                    cx = x;
                    cy = y;
                } else if (upper == 'H') {
                    float x = number(tokens, cursor++);
                    if (relative) x += cx;
                    path.lineTo(x, cy);
                    cx = x;
                } else if (upper == 'V') {
                    float y = number(tokens, cursor++);
                    if (relative) y += cy;
                    path.lineTo(cx, y);
                    cy = y;
                } else if (upper == 'Q' || upper == 'T') {
                    float qx;
                    float qy;
                    if (upper == 'T') {
                        if (previous == 'Q' || previous == 'T') {
                            qx = cx * 2f - quadControlX;
                            qy = cy * 2f - quadControlY;
                        } else {
                            qx = cx;
                            qy = cy;
                        }
                    } else {
                        qx = number(tokens, cursor++);
                        qy = number(tokens, cursor++);
                        if (relative) {
                            qx += cx;
                            qy += cy;
                        }
                    }
                    float x = number(tokens, cursor++);
                    float y = number(tokens, cursor++);
                    if (relative) {
                        x += cx;
                        y += cy;
                    }
                    path.quadTo(qx, qy, x, y);
                    quadControlX = qx;
                    quadControlY = qy;
                    cx = x;
                    cy = y;
                } else if (upper == 'C' || upper == 'S') {
                    float x1;
                    float y1;
                    if (upper == 'S') {
                        if (previous == 'C' || previous == 'S') {
                            x1 = cx * 2f - cubicControlX;
                            y1 = cy * 2f - cubicControlY;
                        } else {
                            x1 = cx;
                            y1 = cy;
                        }
                    } else {
                        x1 = number(tokens, cursor++);
                        y1 = number(tokens, cursor++);
                        if (relative) {
                            x1 += cx;
                            y1 += cy;
                        }
                    }
                    float x2 = number(tokens, cursor++);
                    float y2 = number(tokens, cursor++);
                    float x3 = number(tokens, cursor++);
                    float y3 = number(tokens, cursor++);
                    if (relative) {
                        x2 += cx;
                        y2 += cy;
                        x3 += cx;
                        y3 += cy;
                    }
                    path.cubicTo(x1, y1, x2, y2, x3, y3);
                    cubicControlX = x2;
                    cubicControlY = y2;
                    cx = x3;
                    cy = y3;
                } else if (upper == 'A') {
                    float rx = number(tokens, cursor++);
                    float ry = number(tokens, cursor++);
                    float rotation = number(tokens, cursor++);
                    boolean largeArc = number(tokens, cursor++) != 0f;
                    boolean sweep = number(tokens, cursor++) != 0f;
                    float x = number(tokens, cursor++);
                    float y = number(tokens, cursor++);
                    if (relative) {
                        x += cx;
                        y += cy;
                    }
                    appendArc(path, cx, cy, rx, ry, rotation, largeArc, sweep, x, y);
                    cx = x;
                    cy = y;
                } else {
                    throw error("unsupported command " + command);
                }
                previous = upper;
                if (upper == 'M') upper = 'L';
                first = false;
            }
        }
        return path;
    }

    private static void appendArc(Path path, float x1, float y1, float rx, float ry,
                                  float rotationDegrees, boolean largeArc, boolean sweep,
                                  float x2, float y2) {
        if (x1 == x2 && y1 == y2) return;
        rx = Math.abs(rx);
        ry = Math.abs(ry);
        if (rx == 0f || ry == 0f) {
            path.lineTo(x2, y2);
            return;
        }
        double phi = Math.toRadians(rotationDegrees % 360f);
        double cosPhi = Math.cos(phi);
        double sinPhi = Math.sin(phi);
        double dx = (x1 - x2) / 2.0;
        double dy = (y1 - y2) / 2.0;
        double x1p = cosPhi * dx + sinPhi * dy;
        double y1p = -sinPhi * dx + cosPhi * dy;
        double radiiScale = x1p * x1p / (rx * rx) + y1p * y1p / (ry * ry);
        if (radiiScale > 1.0) {
            double scale = Math.sqrt(radiiScale);
            rx = (float) (rx * scale);
            ry = (float) (ry * scale);
        }
        double rx2 = rx * rx;
        double ry2 = ry * ry;
        double x1p2 = x1p * x1p;
        double y1p2 = y1p * y1p;
        double denominator = rx2 * y1p2 + ry2 * x1p2;
        double coefficient = denominator == 0.0 ? 0.0 : Math.sqrt(Math.max(0.0,
                (rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2) / denominator));
        if (largeArc == sweep) coefficient = -coefficient;
        double cxp = coefficient * rx * y1p / ry;
        double cyp = -coefficient * ry * x1p / rx;
        double centerX = cosPhi * cxp - sinPhi * cyp + (x1 + x2) / 2.0;
        double centerY = sinPhi * cxp + cosPhi * cyp + (y1 + y2) / 2.0;
        double theta1 = angle(1, 0, (x1p - cxp) / rx, (y1p - cyp) / ry);
        double delta = angle((x1p - cxp) / rx, (y1p - cyp) / ry,
                (-x1p - cxp) / rx, (-y1p - cyp) / ry);
        if (!sweep && delta > 0) delta -= Math.PI * 2;
        else if (sweep && delta < 0) delta += Math.PI * 2;
        int segments = Math.max(1, (int) Math.ceil(Math.abs(delta) / (Math.PI / 2)));
        double step = delta / segments;
        for (int i = 0; i < segments; i++) {
            double start = theta1 + i * step;
            double end = start + step;
            double alpha = 4.0 / 3.0 * Math.tan((end - start) / 4.0);
            double cosStart = Math.cos(start);
            double sinStart = Math.sin(start);
            double cosEnd = Math.cos(end);
            double sinEnd = Math.sin(end);
            float c1x = mapX(centerX, rx, ry, cosStart - alpha * sinStart,
                    sinStart + alpha * cosStart, cosPhi, sinPhi);
            float c1y = mapY(centerY, rx, ry, cosStart - alpha * sinStart,
                    sinStart + alpha * cosStart, cosPhi, sinPhi);
            float c2x = mapX(centerX, rx, ry, cosEnd + alpha * sinEnd,
                    sinEnd - alpha * cosEnd, cosPhi, sinPhi);
            float c2y = mapY(centerY, rx, ry, cosEnd + alpha * sinEnd,
                    sinEnd - alpha * cosEnd, cosPhi, sinPhi);
            float ex = i == segments - 1 ? x2
                    : mapX(centerX, rx, ry, cosEnd, sinEnd, cosPhi, sinPhi);
            float ey = i == segments - 1 ? y2
                    : mapY(centerY, rx, ry, cosEnd, sinEnd, cosPhi, sinPhi);
            path.cubicTo(c1x, c1y, c2x, c2y, ex, ey);
        }
    }

    private static float mapX(double center, double rx, double ry, double x, double y,
                              double cosPhi, double sinPhi) {
        return (float) (center + rx * x * cosPhi - ry * y * sinPhi);
    }

    private static float mapY(double center, double rx, double ry, double x, double y,
                              double cosPhi, double sinPhi) {
        return (float) (center + rx * x * sinPhi + ry * y * cosPhi);
    }

    private static double angle(double ux, double uy, double vx, double vy) {
        return Math.atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    }

    private static ArrayList<String> tokenize(String data) {
        ArrayList<String> tokens = new ArrayList<String>();
        int index = 0;
        while (index < data.length()) {
            char c = data.charAt(index);
            if (Character.isWhitespace(c) || c == ',') {
                index++;
            } else if (Character.isLetter(c)) {
                tokens.add(String.valueOf(c));
                index++;
            } else {
                int start = index;
                if (c == '-' || c == '+') index++;
                boolean dot = false;
                while (index < data.length()) {
                    char n = data.charAt(index);
                    if (Character.isDigit(n)) {
                        index++;
                    } else if (n == '.' && !dot) {
                        dot = true;
                        index++;
                    } else {
                        break;
                    }
                }
                if (index == start) throw error("bad number");
                tokens.add(data.substring(start, index));
            }
        }
        return tokens;
    }

    private static boolean isCommand(String token) {
        return token.length() == 1 && Character.isLetter(token.charAt(0));
    }

    private static float number(ArrayList<String> tokens, int index) {
        if (index < 0 || index >= tokens.size() || isCommand(tokens.get(index))) {
            throw error("missing pathData argument");
        }
        try {
            return Float.parseFloat(tokens.get(index));
        } catch (Throwable failure) {
            throw error("bad pathData number " + tokens.get(index));
        }
    }

    private static IllegalArgumentException error(String message) {
        return new IllegalArgumentException(message);
    }
}
