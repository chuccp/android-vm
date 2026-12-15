package android.text;

/**
 * TextPaint is the Paint subclass used by spans and by AndroidX emoji/text
 * helpers. Only the public state read by those helpers is modeled.
 */
public class TextPaint extends android.graphics.Paint {
    public int baselineShift;
    public int bgColor;
    public float density = 1.0f;
    public int linkColor;
    public int[] drawableState;
    public int underlineColor;
    public float underlineThickness;
    public boolean underlineText;

    public TextPaint() {
        super();
    }

    public TextPaint(int flags) {
        super(flags);
    }

    public TextPaint(android.graphics.Paint paint) {
        super(paint);
    }

    public void set(TextPaint tp) {
        if (tp == null) return;
        super.set(tp);
        baselineShift = tp.baselineShift;
        bgColor = tp.bgColor;
        density = tp.density;
        linkColor = tp.linkColor;
        drawableState = tp.drawableState;
        underlineColor = tp.underlineColor;
        underlineThickness = tp.underlineThickness;
        underlineText = tp.underlineText;
    }
}
