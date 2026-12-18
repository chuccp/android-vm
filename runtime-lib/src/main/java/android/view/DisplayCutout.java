package android.view;

/**
 * Guest 侧 android.view.DisplayCutout（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class DisplayCutout {

    public DisplayCutout() {
    }

    public DisplayCutout(android.graphics.Insets a0, android.graphics.Rect a1, android.graphics.Rect a2, android.graphics.Rect a3, android.graphics.Rect a4) {
    }

    public DisplayCutout(android.graphics.Insets a0, android.graphics.Rect a1, android.graphics.Rect a2, android.graphics.Rect a3, android.graphics.Rect a4, android.graphics.Insets a5) {
    }

    public DisplayCutout(android.graphics.Rect a0, java.util.List a1) {
    }

    public android.graphics.Insets getWaterfallInsets() {
        return null;
    }

    public int getSafeInsetTop() {
        return 0;
    }

    public int getSafeInsetBottom() {
        return 0;
    }

    public int getSafeInsetLeft() {
        return 0;
    }

    public int getSafeInsetRight() {
        return 0;
    }

    public java.util.List getBoundingRects() {
        return null;
    }

    public android.graphics.Rect getBoundingRectLeft() {
        return null;
    }

    public android.graphics.Rect getBoundingRectTop() {
        return null;
    }

    public android.graphics.Rect getBoundingRectRight() {
        return null;
    }

    public android.graphics.Rect getBoundingRectBottom() {
        return null;
    }

    public android.graphics.Path getCutoutPath() {
        return null;
    }

    public int hashCode() {
        return 0;
    }

    public boolean equals(java.lang.Object a0) {
        return false;
    }

    public java.lang.String toString() {
        return null;
    }

    public final class Builder {

        public Builder() {
        }

        public android.view.DisplayCutout build() {
            return null;
        }

        public android.view.DisplayCutout.Builder setSafeInsets(android.graphics.Insets a0) {
            return null;
        }

        public android.view.DisplayCutout.Builder setWaterfallInsets(android.graphics.Insets a0) {
            return null;
        }

        public android.view.DisplayCutout.Builder setBoundingRectLeft(android.graphics.Rect a0) {
            return null;
        }

        public android.view.DisplayCutout.Builder setBoundingRectTop(android.graphics.Rect a0) {
            return null;
        }

        public android.view.DisplayCutout.Builder setBoundingRectRight(android.graphics.Rect a0) {
            return null;
        }

        public android.view.DisplayCutout.Builder setBoundingRectBottom(android.graphics.Rect a0) {
            return null;
        }

        public android.view.DisplayCutout.Builder setCutoutPath(android.graphics.Path a0) {
            return null;
        }
    }
}
