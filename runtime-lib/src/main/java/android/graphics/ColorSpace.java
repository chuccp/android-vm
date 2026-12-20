package android.graphics;

/**
 * Minimal android.graphics.ColorSpace surface. Image decoding always produces
 * sRGB ARGB_8888 bitmaps; this type carries the named-color-space identity used
 * by Bitmap and BitmapFactory.Options.
 */
public class ColorSpace {

    public enum Named {
        SRGB,
        LINEAR_SRGB,
        EXTENDED_SRGB,
        LINEAR_EXTENDED_SRGB,
        DISPLAY_P3,
        ACES,
        ACESCG,
        BT709,
        BT2020,
        DCI_P3,
        ADOBE_RGB,
        PRO_PHOTO_RGB,
        XYZ
    }

    private static final ColorSpace SRGB_INSTANCE = new ColorSpace(Named.SRGB);

    private final Named named;

    public ColorSpace() {
        this(Named.SRGB);
    }

    private ColorSpace(Named named) {
        this.named = named != null ? named : Named.SRGB;
    }

    public static ColorSpace get(Named named) {
        if (named == Named.SRGB) return SRGB_INSTANCE;
        return new ColorSpace(named);
    }

    public String getName() {
        return named.name();
    }

    public boolean isWideGamut() {
        return named == Named.DISPLAY_P3
                || named == Named.LINEAR_EXTENDED_SRGB
                || named == Named.EXTENDED_SRGB
                || named == Named.ACES
                || named == Named.ACESCG
                || named == Named.BT2020
                || named == Named.DCI_P3
                || named == Named.PRO_PHOTO_RGB;
    }

    public boolean isSrgb() {
        return named == Named.SRGB;
    }

    @Override
    public boolean equals(Object other) {
        return other instanceof ColorSpace && ((ColorSpace) other).named == named;
    }

    @Override
    public int hashCode() {
        return named.hashCode();
    }

    @Override
    public String toString() {
        return "ColorSpace(" + named + ")";
    }

    public enum Model {


        RGB, XYZ, LAB, CMYK;

        public int getComponentCount() {
            return 0;
        }
    }
}
