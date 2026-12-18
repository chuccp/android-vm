package android.graphics.drawable;

/**
 * Guest 侧 android.graphics.drawable.DrawableContainer（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class DrawableContainer extends android.graphics.drawable.Drawable implements android.graphics.drawable.Drawable.Callback {

    public DrawableContainer() {
    }

    public void draw(android.graphics.Canvas a0) {
    }

    public int getChangingConfigurations() {
        return 0;
    }

    public boolean getPadding(android.graphics.Rect a0) {
        return false;
    }

    public android.graphics.Insets getOpticalInsets() {
        return null;
    }

    public void getOutline(android.graphics.Outline a0) {
    }

    public void setAlpha(int a0) {
    }

    public int getAlpha() {
        return 0;
    }

    public void setDither(boolean a0) {
    }

    public void setColorFilter(android.graphics.ColorFilter a0) {
    }

    public void setTintList(android.content.res.ColorStateList a0) {
    }

    public void setTintBlendMode(android.graphics.BlendMode a0) {
    }

    public void setEnterFadeDuration(int a0) {
    }

    public void setExitFadeDuration(int a0) {
    }

    public void onBoundsChange(android.graphics.Rect a0) {
    }

    public boolean isStateful() {
        return false;
    }

    public boolean hasFocusStateSpecified() {
        return false;
    }

    public void setAutoMirrored(boolean a0) {
    }

    public boolean isAutoMirrored() {
        return false;
    }

    public void jumpToCurrentState() {
    }

    public void setHotspot(float a0, float a1) {
    }

    public void setHotspotBounds(int a0, int a1, int a2, int a3) {
    }

    public void getHotspotBounds(android.graphics.Rect a0) {
    }

    public boolean onStateChange(int[] a0) {
        return false;
    }

    public boolean onLevelChange(int a0) {
        return false;
    }

    public boolean onLayoutDirectionChanged(int a0) {
        return false;
    }

    public int getIntrinsicWidth() {
        return 0;
    }

    public int getIntrinsicHeight() {
        return 0;
    }

    public int getMinimumWidth() {
        return 0;
    }

    public int getMinimumHeight() {
        return 0;
    }

    public void invalidateDrawable(android.graphics.drawable.Drawable a0) {
    }

    public void scheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1, long a2) {
    }

    public void unscheduleDrawable(android.graphics.drawable.Drawable a0, java.lang.Runnable a1) {
    }

    public boolean setVisible(boolean a0, boolean a1) {
        return false;
    }

    public int getOpacity() {
        return 0;
    }

    public boolean selectDrawable(int a0) {
        return false;
    }

    public android.graphics.drawable.Drawable getCurrent() {
        return null;
    }

    public void applyTheme(android.content.res.Resources.Theme a0) {
    }

    public boolean canApplyTheme() {
        return false;
    }

    public android.graphics.drawable.Drawable.ConstantState getConstantState() {
        return null;
    }

    public android.graphics.drawable.Drawable mutate() {
        return null;
    }

    public void setConstantState(android.graphics.drawable.DrawableContainer.DrawableContainerState a0) {
    }

    public abstract class DrawableContainerState extends android.graphics.drawable.Drawable.ConstantState {

        public DrawableContainerState() {
        }

        public int getChangingConfigurations() {
            return 0;
        }

        public int addChild(android.graphics.drawable.Drawable a0) {
            return 0;
        }

        public int getChildCount() {
            return 0;
        }

        public android.graphics.drawable.Drawable[] getChildren() {
            return null;
        }

        public android.graphics.drawable.Drawable getChild(int a0) {
            return null;
        }

        public boolean canApplyTheme() {
            return false;
        }

        public void setVariablePadding(boolean a0) {
        }

        public android.graphics.Rect getConstantPadding() {
            return null;
        }

        public void setConstantSize(boolean a0) {
        }

        public boolean isConstantSize() {
            return false;
        }

        public int getConstantWidth() {
            return 0;
        }

        public int getConstantHeight() {
            return 0;
        }

        public int getConstantMinimumWidth() {
            return 0;
        }

        public int getConstantMinimumHeight() {
            return 0;
        }

        public void computeConstantSize() {
        }

        public void setEnterFadeDuration(int a0) {
        }

        public int getEnterFadeDuration() {
            return 0;
        }

        public void setExitFadeDuration(int a0) {
        }

        public int getExitFadeDuration() {
            return 0;
        }

        public int getOpacity() {
            return 0;
        }

        public boolean isStateful() {
            return false;
        }

        public void growArray(int a0, int a1) {
        }

        public boolean canConstantState() {
            return false;
        }
    }
}
