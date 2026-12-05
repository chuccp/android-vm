package android.graphics;

/** Convex outline used for clipping and shadows. */
public final class Outline {
    private static final int TYPE_EMPTY = 0;
    private static final int TYPE_RECT = 1;
    private static final int TYPE_ROUND_RECT = 2;
    private static final int TYPE_OVAL = 3;
    private static final int TYPE_PATH = 4;

    private int type;
    private final Rect rect = new Rect();
    private float radius;
    private float alpha = 1f;
    private Path path;

    public Outline() { }

    public Outline(Outline source) {
        set(source);
    }

    public void set(Outline source) {
        if (source == null) {
            setEmpty();
            return;
        }
        type = source.type;
        rect.set(source.rect);
        radius = source.radius;
        alpha = source.alpha;
        path = source.path == null ? null : new Path(source.path);
    }

    public void setEmpty() {
        type = TYPE_EMPTY;
        rect.setEmpty();
        radius = 0f;
        alpha = 1f;
        path = null;
    }
    public boolean isEmpty() { return type == TYPE_EMPTY; }
    public boolean canClip() { return type == TYPE_RECT || type == TYPE_ROUND_RECT; }
    public float getRadius() { return radius; }
    public void setAlpha(float alpha) {
        if (alpha < 0f || alpha > 1f) throw new IllegalArgumentException("alpha");
        this.alpha = alpha;
    }
    public float getAlpha() { return alpha; }
    public void setRect(int left, int top, int right, int bottom) {
        rect.set(left, top, right, bottom);
        type = TYPE_RECT;
        radius = 0f;
        path = null;
    }
    public void setRect(Rect value) {
        if (value == null) {
            setEmpty();
        } else {
            setRect(value.left, value.top, value.right, value.bottom);
        }
    }
    public void setRoundRect(int left, int top, int right, int bottom, float radius) {
        rect.set(left, top, right, bottom);
        this.radius = Math.max(0f, radius);
        type = TYPE_ROUND_RECT;
        path = null;
    }
    public void setRoundRect(Rect value, float radius) {
        if (value == null) setEmpty();
        else setRoundRect(value.left, value.top, value.right, value.bottom, radius);
    }
    public void setOval(int left, int top, int right, int bottom) {
        rect.set(left, top, right, bottom);
        type = TYPE_OVAL;
        radius = 0f;
        path = null;
    }
    public void setOval(Rect value) {
        if (value == null) setEmpty();
        else setOval(value.left, value.top, value.right, value.bottom);
    }
    public void setConvexPath(Path path) { setPath(path); }
    public void setPath(Path path) {
        this.path = path == null ? null : new Path(path);
        type = path == null ? TYPE_EMPTY : TYPE_PATH;
    }
    public boolean getRect(Rect out) {
        if (out == null) return false;
        out.set(rect);
        return type != TYPE_EMPTY;
    }
    public void offset(int dx, int dy) {
        rect.offset(dx, dy);
        if (path != null) path.offset(dx, dy);
    }
}
