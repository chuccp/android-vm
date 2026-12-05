package android.view;

import android.graphics.Insets;
import android.graphics.Path;
import android.graphics.Rect;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/** Immutable display-cutout geometry and safe insets. */
public final class DisplayCutout {
    private final Insets safeInsets;
    private final Insets waterfallInsets;
    private final Rect boundTop;
    private final Rect boundBottom;
    private final Rect boundLeft;
    private final Rect boundRight;
    private final List<Rect> boundingRects;
    private final Path cutoutPath;

    public DisplayCutout(Insets safeInsets, Rect boundLeft, Rect boundTop,
                         Rect boundRight, Rect boundBottom) {
        this(safeInsets, boundLeft, boundTop, boundRight, boundBottom, Insets.NONE, null);
    }

    public DisplayCutout(Insets safeInsets, Rect boundLeft, Rect boundTop,
                         Rect boundRight, Rect boundBottom, Insets waterfallInsets) {
        this(safeInsets, boundLeft, boundTop, boundRight, boundBottom, waterfallInsets, null);
    }

    private DisplayCutout(Insets safeInsets, Rect boundLeft, Rect boundTop,
                          Rect boundRight, Rect boundBottom, Insets waterfallInsets,
                          Path path) {
        this.safeInsets = safeInsets == null ? Insets.NONE : safeInsets;
        this.waterfallInsets = waterfallInsets == null ? Insets.NONE : waterfallInsets;
        this.boundLeft = copyOrEmpty(boundLeft);
        this.boundTop = copyOrEmpty(boundTop);
        this.boundRight = copyOrEmpty(boundRight);
        this.boundBottom = copyOrEmpty(boundBottom);
        ArrayList<Rect> rects = new ArrayList<>();
        if (!this.boundLeft.isEmpty()) rects.add(this.boundLeft);
        if (!this.boundTop.isEmpty()) rects.add(this.boundTop);
        if (!this.boundRight.isEmpty()) rects.add(this.boundRight);
        if (!this.boundBottom.isEmpty()) rects.add(this.boundBottom);
        boundingRects = Collections.unmodifiableList(rects);
        cutoutPath = path == null ? null : new Path(path);
    }

    public DisplayCutout(Rect safeInsets, List<Rect> boundingRects) {
        Rect safe = safeInsets == null ? new Rect() : safeInsets;
        this.safeInsets = Insets.of(safe.left, safe.top, safe.right, safe.bottom);
        this.waterfallInsets = Insets.NONE;
        this.boundTop = copyOrEmpty(boundingRects != null && boundingRects.size() > 0
                ? boundingRects.get(0) : null);
        this.boundBottom = copyOrEmpty(boundingRects != null && boundingRects.size() > 1
                ? boundingRects.get(1) : null);
        this.boundLeft = copyOrEmpty(boundingRects != null && boundingRects.size() > 2
                ? boundingRects.get(2) : null);
        this.boundRight = copyOrEmpty(boundingRects != null && boundingRects.size() > 3
                ? boundingRects.get(3) : null);
        this.boundingRects = boundingRects == null
                ? Collections.<Rect>emptyList()
                : Collections.unmodifiableList(new ArrayList<>(boundingRects));
        this.cutoutPath = null;
    }

    public int getSafeInsetLeft() { return safeInsets.left; }
    public int getSafeInsetTop() { return safeInsets.top; }
    public int getSafeInsetRight() { return safeInsets.right; }
    public int getSafeInsetBottom() { return safeInsets.bottom; }
    public Insets getWaterfallInsets() { return waterfallInsets; }
    public List<Rect> getBoundingRects() { return boundingRects; }
    public Rect getBoundingRectLeft() { return new Rect(boundLeft); }
    public Rect getBoundingRectTop() { return new Rect(boundTop); }
    public Rect getBoundingRectRight() { return new Rect(boundRight); }
    public Rect getBoundingRectBottom() { return new Rect(boundBottom); }
    public Path getCutoutPath() { return cutoutPath == null ? null : new Path(cutoutPath); }

    public static final class Builder {
        private Insets safeInsets = Insets.NONE;
        private Insets waterfallInsets = Insets.NONE;
        private Rect left;
        private Rect top;
        private Rect right;
        private Rect bottom;
        private Path cutoutPath;

        public Builder() { }
        public Builder setSafeInsets(Insets value) {
            safeInsets = value == null ? Insets.NONE : value;
            return this;
        }
        public Builder setWaterfallInsets(Insets value) {
            waterfallInsets = value == null ? Insets.NONE : value;
            return this;
        }
        public Builder setBoundingRectLeft(Rect value) { left = copy(value); return this; }
        public Builder setBoundingRectTop(Rect value) { top = copy(value); return this; }
        public Builder setBoundingRectRight(Rect value) { right = copy(value); return this; }
        public Builder setBoundingRectBottom(Rect value) { bottom = copy(value); return this; }
        public Builder setCutoutPath(Path value) {
            cutoutPath = value == null ? null : new Path(value);
            return this;
        }
        public DisplayCutout build() {
            return new DisplayCutout(safeInsets, left, top, right, bottom,
                    waterfallInsets, cutoutPath);
        }
        private static Rect copy(Rect value) {
            return value == null ? null : new Rect(value);
        }
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof DisplayCutout)) return false;
        DisplayCutout o = (DisplayCutout) other;
        return safeInsets.equals(o.safeInsets) && boundingRects.equals(o.boundingRects);
    }

    @Override public int hashCode() { return 31 * safeInsets.hashCode() + boundingRects.hashCode(); }

    @Override
    public String toString() {
        return "DisplayCutout{safe=" + safeInsets + ", bounds=" + boundingRects + "}";
    }

    private static Rect copyOrEmpty(Rect rect) {
        return rect == null ? new Rect() : new Rect(rect);
    }
}
