package android.view;

import android.graphics.RectF;

import java.util.Arrays;

/** Rounded-rectangle blur region with per-corner radii. */
public final class RoundedRectBlurRegion extends BlurRegion {
    private final RectF bounds = new RectF();
    private final float[] cornerRadii = new float[8];

    public RoundedRectBlurRegion() { }

    public RoundedRectBlurRegion(RectF bounds, float[] radii, float alpha, float blurRadius) {
        setBounds(bounds);
        setCornerRadii(radii);
        setAlpha(alpha);
        setBlurRadius(blurRadius);
    }

    public RectF getBounds() { return new RectF(bounds); }
    public float[] getCornerRadii() { return cornerRadii.clone(); }
    public void setBounds(RectF value) {
        if (value == null) throw new NullPointerException("bounds");
        bounds.set(value);
    }
    public void setCornerRadii(float radius) {
        Arrays.fill(cornerRadii, radius);
    }
    public void setCornerRadii(float[] radii) {
        if (radii == null) throw new NullPointerException("cornerRadii");
        if (radii.length != 8) throw new IllegalArgumentException("Expected 8 radii");
        System.arraycopy(radii, 0, cornerRadii, 0, 8);
    }
    @Override public RoundedRectBlurRegion copy() {
        RoundedRectBlurRegion copy = new RoundedRectBlurRegion(bounds, cornerRadii,
                getAlpha(), getBlurRadius());
        copyBaseTo(copy);
        return copy;
    }
    @Override public boolean equals(Object other) {
        if (!(other instanceof RoundedRectBlurRegion)) return false;
        RoundedRectBlurRegion region = (RoundedRectBlurRegion) other;
        return bounds.equals(region.bounds)
                && Arrays.equals(cornerRadii, region.cornerRadii)
                && Float.compare(getAlpha(), region.getAlpha()) == 0
                && Float.compare(getBlurRadius(), region.getBlurRadius()) == 0;
    }
    @Override public int hashCode() {
        int result = bounds.hashCode();
        result = 31 * result + Arrays.hashCode(cornerRadii);
        result = 31 * result + Float.floatToIntBits(getAlpha());
        return 31 * result + Float.floatToIntBits(getBlurRadius());
    }
}
