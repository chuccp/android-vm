package android.view;

/** Shared alpha and radius state for compositor blur regions. */
public abstract class BlurRegion {
    private float alpha = 1f;
    private float blurRadius;

    protected BlurRegion() { }

    public abstract BlurRegion copy();
    public float getAlpha() { return alpha; }
    public float getBlurRadius() { return blurRadius; }
    public void setAlpha(float alpha) {
        if (alpha < 0f || alpha > 1f) {
            throw new IllegalArgumentException("Alpha must be in [0, 1]");
        }
        this.alpha = alpha;
    }
    public void setBlurRadius(float blurRadius) {
        if (blurRadius < 0f) {
            throw new IllegalArgumentException("Blur radius must be non-negative");
        }
        this.blurRadius = blurRadius;
    }
    protected final void copyBaseTo(BlurRegion target) {
        target.alpha = alpha;
        target.blurRadius = blurRadius;
    }
    @Override public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof BlurRegion)) return false;
        BlurRegion region = (BlurRegion) other;
        return Float.compare(alpha, region.alpha) == 0
                && Float.compare(blurRadius, region.blurRadius) == 0;
    }
    @Override public int hashCode() {
        return 31 * Float.floatToIntBits(alpha) + Float.floatToIntBits(blurRadius);
    }
}
