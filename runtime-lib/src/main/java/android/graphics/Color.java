package android.graphics;

/**
 * Guest 侧 android.graphics.Color（lib 实现，AOSP 面与取色口径一致）。
 *
 * <p>颜色在这里只是 ARGB int 的编码/解码状态面：按位打包、分量抽取、名称解析、
 * HSV 互转。任何真实像素合成都在宿主按场景节点完成，不经过本类。
 *
 * <p>缺失时会在 RecyclerView/ViewPager2 的测量路径上抛 NoClassDefFoundError，
 * 把整窗 measure 打断（首帧 bounds 全 0，界面空白）。
 */
public class Color {
    public static final int BLACK = 0xFF000000;
    public static final int DKGRAY = 0xFF444444;
    public static final int GRAY = 0xFF888888;
    public static final int LTGRAY = 0xFFCCCCCC;
    public static final int WHITE = 0xFFFFFFFF;
    public static final int RED = 0xFFFF0000;
    public static final int GREEN = 0xFF00FF00;
    public static final int BLUE = 0xFF0000FF;
    public static final int YELLOW = 0xFFFFFF00;
    public static final int CYAN = 0xFF00FFFF;
    public static final int MAGENTA = 0xFFFF00FF;
    public static final int TRANSPARENT = 0;

    private Color() {
    }

    public static int alpha(int color) {
        return color >>> 24;
    }

    public static int red(int color) {
        return (color >> 16) & 0xFF;
    }

    public static int green(int color) {
        return (color >> 8) & 0xFF;
    }

    public static int blue(int color) {
        return color & 0xFF;
    }

    public static int rgb(int red, int green, int blue) {
        return (0xFF << 24) | (red << 16) | (green << 8) | blue;
    }

    public static int argb(int alpha, int red, int green, int blue) {
        return (alpha << 24) | (red << 16) | (green << 8) | blue;
    }

    public static int parseColor(String colorString) {
        if (colorString == null) {
            throw new IllegalArgumentException("Unknown color");
        }
        if (colorString.length() > 0 && colorString.charAt(0) == '#') {
            int len = colorString.length();
            if (len == 4) {
                int r = hex(colorString.charAt(1));
                int g = hex(colorString.charAt(2));
                int b = hex(colorString.charAt(3));
                return 0xFF000000 | (r * 17) << 16 | (g * 17) << 8 | (b * 17);
            }
            if (len == 5) {
                int a = hex(colorString.charAt(1));
                int r = hex(colorString.charAt(2));
                int g = hex(colorString.charAt(3));
                int b = hex(colorString.charAt(4));
                return (a * 17) << 24 | (r * 17) << 16 | (g * 17) << 8 | (b * 17);
            }
            if (len == 7) return 0xFF000000 | parseHex(colorString, 1);
            if (len == 9) return parseHex(colorString, 1);
            throw new IllegalArgumentException("Unknown color");
        }
        String name = colorString.toLowerCase();
        if (name.equals("black")) return BLACK;
        if (name.equals("darkgray") || name.equals("darkgrey")) return DKGRAY;
        if (name.equals("gray") || name.equals("grey")) return GRAY;
        if (name.equals("lightgray") || name.equals("lightgrey")) return LTGRAY;
        if (name.equals("white")) return WHITE;
        if (name.equals("red")) return RED;
        if (name.equals("green")) return GREEN;
        if (name.equals("blue")) return BLUE;
        if (name.equals("yellow")) return YELLOW;
        if (name.equals("cyan") || name.equals("aqua")) return CYAN;
        if (name.equals("magenta") || name.equals("fuchsia")) return MAGENTA;
        if (name.equals("lime")) return GREEN;
        if (name.equals("maroon")) return 0xFF800000;
        if (name.equals("navy")) return 0xFF000080;
        if (name.equals("olive")) return 0xFF808000;
        if (name.equals("purple")) return 0xFF800080;
        if (name.equals("silver")) return 0xFFC0C0C0;
        if (name.equals("teal")) return 0xFF008080;
        if (name.equals("transparent")) return TRANSPARENT;
        throw new IllegalArgumentException("Unknown color");
    }

    private static int hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        throw new IllegalArgumentException("Unknown color");
    }

    private static int parseHex(String s, int start) {
        int value = 0;
        for (int i = start; i < s.length(); i++) {
            value = (value << 4) | hex(s.charAt(i));
        }
        return value;
    }

    public static void colorToHSV(int color, float[] hsv) {
        int r = red(color);
        int g = green(color);
        int b = blue(color);
        int max = r > g ? (r > b ? r : b) : (g > b ? g : b);
        int min = r < g ? (r < b ? r : b) : (g < b ? g : b);
        int delta = max - min;
        float v = max / 255f;
        float s = max == 0 ? 0f : (float) delta / (float) max;
        float h;
        if (delta == 0) {
            h = 0f;
        } else if (max == r) {
            h = 60f * (((float) (g - b)) / (float) delta);
        } else if (max == g) {
            h = 60f * (((float) (b - r)) / (float) delta + 2f);
        } else {
            h = 60f * (((float) (r - g)) / (float) delta + 4f);
        }
        if (h < 0f) h += 360f;
        hsv[0] = h;
        hsv[1] = s;
        hsv[2] = v;
    }

    public static int HSVToColor(float[] hsv) {
        return HSVToColor(0xFF, hsv);
    }

    public static int HSVToColor(int alpha, float[] hsv) {
        if (hsv.length < 3) {
            throw new RuntimeException("3 components required for hsv");
        }
        float h = hsv[0];
        float s = hsv[1] < 0f ? 0f : (hsv[1] > 1f ? 1f : hsv[1]);
        float v = hsv[2] < 0f ? 0f : (hsv[2] > 1f ? 1f : hsv[2]);
        if (h >= 360f) h = 0f;
        if (h < 0f) h = 0f;
        float c = v * s;
        float hp = h / 60f;
        float x = c * (1f - Math.abs(hp % 2f - 1f));
        float r1;
        float g1;
        float b1;
        if (hp < 1f) { r1 = c; g1 = x; b1 = 0f; }
        else if (hp < 2f) { r1 = x; g1 = c; b1 = 0f; }
        else if (hp < 3f) { r1 = 0f; g1 = c; b1 = x; }
        else if (hp < 4f) { r1 = 0f; g1 = x; b1 = c; }
        else if (hp < 5f) { r1 = x; g1 = 0f; b1 = c; }
        else { r1 = c; g1 = 0f; b1 = x; }
        float m = v - c;
        return argb(clamp255((float) alpha), clamp255((r1 + m) * 255f),
                clamp255((g1 + m) * 255f), clamp255((b1 + m) * 255f));
    }

    private static int clamp255(float value) {
        int i = Math.round(value);
        if (i < 0) return 0;
        if (i > 255) return 255;
        return i;
    }

    public static String toString(int color) {
        return "#" + Integer.toHexString(color);
    }
}
