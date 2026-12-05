package android.widget;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.util.AttributeSet;
import android.view.View;

import java.util.Calendar;
import java.util.TimeZone;

/** Analog clock rendered with Canvas paths. */
public class AnalogClock extends View {
    private final Paint dialPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint hourPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint minutePaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Paint secondPaint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final Calendar calendar = Calendar.getInstance();
    private TimeZone timeZone = TimeZone.getDefault();
    private long lastDrawMinute = -1L;
    private boolean visibilityAggregated = true;
    private android.graphics.BlendMode dialBlendMode;
    private android.graphics.BlendMode hourHandBlendMode;
    private android.graphics.BlendMode minuteHandBlendMode;
    private android.graphics.BlendMode secondHandBlendMode;
    private android.graphics.drawable.Drawable dial;
    private android.graphics.drawable.Drawable hourHand;
    private android.graphics.drawable.Drawable minuteHand;
    private android.graphics.drawable.Drawable secondHand;

    public AnalogClock(Context context) { this(context, null); }
    public AnalogClock(Context context, AttributeSet attrs) { this(context, attrs, 0); }
    public AnalogClock(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }
    public AnalogClock(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        dialPaint.setStyle(Paint.Style.STROKE);
        dialPaint.setStrokeWidth(4f);
        dialPaint.setColor(0xFF212121);
        hourPaint.setStrokeWidth(8f);
        hourPaint.setStrokeCap(Paint.Cap.ROUND);
        hourPaint.setColor(0xFF212121);
        minutePaint.setStrokeWidth(5f);
        minutePaint.setStrokeCap(Paint.Cap.ROUND);
        minutePaint.setColor(0xFF424242);
        secondPaint.setStrokeWidth(2f);
        secondPaint.setColor(Color.RED);
        setMinimumWidth(96);
        setMinimumHeight(96);
    }

    public void setTimeZone(String id) {
        timeZone = TimeZone.getTimeZone(id == null ? TimeZone.getDefault().getID() : id);
        invalidate();
    }
    public String getTimeZone() { return timeZone.getID(); }

    public void setDial(android.graphics.drawable.Icon icon) {
        dial = icon == null ? null : icon.loadDrawable(getContext());
        invalidate();
    }
    public void setDialTintList(android.content.res.ColorStateList tint) { dialPaint.setColor(tint.getDefaultColor()); }
    public android.content.res.ColorStateList getDialTintList() { return android.content.res.ColorStateList.valueOf(dialPaint.getColor()); }
    public void setDialTintBlendMode(android.graphics.BlendMode mode) {
        dialBlendMode = mode;
    }
    public android.graphics.BlendMode getDialTintBlendMode() { return dialBlendMode; }
    public void setHourHand(android.graphics.drawable.Icon icon) {
        hourHand = icon == null ? null : icon.loadDrawable(getContext());
        invalidate();
    }
    public void setHourHandTintList(android.content.res.ColorStateList tint) { hourPaint.setColor(tint.getDefaultColor()); }
    public android.content.res.ColorStateList getHourHandTintList() { return android.content.res.ColorStateList.valueOf(hourPaint.getColor()); }
    public void setHourHandTintBlendMode(android.graphics.BlendMode mode) {
        hourHandBlendMode = mode;
    }
    public android.graphics.BlendMode getHourHandTintBlendMode() { return hourHandBlendMode; }
    public void setMinuteHand(android.graphics.drawable.Icon icon) {
        minuteHand = icon == null ? null : icon.loadDrawable(getContext());
        invalidate();
    }
    public void setMinuteHandTintList(android.content.res.ColorStateList tint) { minutePaint.setColor(tint.getDefaultColor()); }
    public android.content.res.ColorStateList getMinuteHandTintList() { return android.content.res.ColorStateList.valueOf(minutePaint.getColor()); }
    public void setMinuteHandTintBlendMode(android.graphics.BlendMode mode) {
        minuteHandBlendMode = mode;
    }
    public android.graphics.BlendMode getMinuteHandTintBlendMode() {
        return minuteHandBlendMode;
    }
    public void setSecondHand(android.graphics.drawable.Icon icon) {
        secondHand = icon == null ? null : icon.loadDrawable(getContext());
        invalidate();
    }
    public void setSecondHandTintList(android.content.res.ColorStateList tint) { secondPaint.setColor(tint.getDefaultColor()); }
    public android.content.res.ColorStateList getSecondHandTintList() { return android.content.res.ColorStateList.valueOf(secondPaint.getColor()); }
    public void setSecondHandTintBlendMode(android.graphics.BlendMode mode) {
        secondHandBlendMode = mode;
    }
    public android.graphics.BlendMode getSecondHandTintBlendMode() {
        return secondHandBlendMode;
    }

    @Override protected void onAttachedToWindow() {
        super.onAttachedToWindow();
        scheduleTick();
    }

    @Override protected void onDetachedFromWindow() {
        removeCallbacks(tick);
        super.onDetachedFromWindow();
    }

    private final Runnable tick = new Runnable() {
        @Override public void run() {
            invalidate();
            postDelayed(this, 1000L);
        }
    };

    private void scheduleTick() {
        removeCallbacks(tick);
        if (visibilityAggregated) postDelayed(tick, 1000L);
    }

    @Override public void onVisibilityAggregated(boolean visible) {
        super.onVisibilityAggregated(visible);
        visibilityAggregated = visible;
        if (visible) scheduleTick(); else removeCallbacks(tick);
    }

    @Override protected void onMeasure(int widthSpec, int heightSpec) {
        int w = getSuggestedMinimumWidth();
        int h = getSuggestedMinimumHeight();
        w = Math.max(w, MeasureSpec.getSize(widthSpec));
        h = Math.max(h, MeasureSpec.getSize(heightSpec));
        int size = Math.min(w > 0 ? w : getSuggestedMinimumWidth(),
                h > 0 ? h : getSuggestedMinimumHeight());
        setMeasuredDimension(resolveSize(size, widthSpec), resolveSize(size, heightSpec));
    }

    @Override protected void onDraw(Canvas canvas) {
        int width = getWidth();
        int height = getHeight();
        float cx = width / 2f;
        float cy = height / 2f;
        float radius = Math.max(1f, Math.min(width, height) * 0.45f);
        canvas.drawCircle(cx, cy, radius, dialPaint);
        calendar.setTimeZone(timeZone);
        long now = System.currentTimeMillis();
        calendar.setTimeInMillis(now);
        float hour = calendar.get(Calendar.HOUR) + calendar.get(Calendar.MINUTE) / 60f;
        float minute = calendar.get(Calendar.MINUTE);
        float second = calendar.get(Calendar.SECOND);
        drawHand(canvas, cx, cy, radius * 0.52f, hour / 12f * 360f, hourPaint);
        drawHand(canvas, cx, cy, radius * 0.74f, minute / 60f * 360f, minutePaint);
        drawHand(canvas, cx, cy, radius * 0.82f, second / 60f * 360f, secondPaint);
        lastDrawMinute = now / 60000L;
    }

    private static void drawHand(Canvas canvas, float cx, float cy,
                                 float length, float degrees, Paint paint) {
        double angle = Math.toRadians(degrees - 90d);
        canvas.drawLine(cx, cy, cx + (float) Math.cos(angle) * length,
                cy + (float) Math.sin(angle) * length, paint);
    }
}
