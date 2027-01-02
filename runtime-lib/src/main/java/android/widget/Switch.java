package android.widget;

import android.content.Context;
import android.content.res.TypedArray;
import android.graphics.drawable.Drawable;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.Switch（lib owner）。
 *
 * <p>继承 CompoundButton 的勾选状态面；尺寸按 AOSP Switch.onMeasure 的
 * switchWidth / switchHeight 口径（thumb/track drawable 固有尺寸）导出，
 * 真实开关控件由宿主侧物化。
 */
public class Switch extends CompoundButton {

    private static final int ATTR_THUMB = 0x01010142;
    private static final int ATTR_TRACK = 0x0101036f;

    private CharSequence mTextOn = "";
    private CharSequence mTextOff = "";
    private boolean mShowText;
    private Drawable mThumbDrawable;
    private Drawable mTrackDrawable;
    private int mThumbResource;
    private int mTrackResource;

    public Switch(Context context) {
        this(context, null);
    }

    public Switch(Context context, AttributeSet attrs) {
        this(context, attrs, 0x0101043f);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr) {
        this(context, attrs, defStyleAttr, 0);
    }

    public Switch(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        setAllCaps(false);
        resetCompoundButtonMetrics();
        if (attrs != null) {
            TypedArray a = context.obtainStyledAttributes(attrs,
                    new int[]{ATTR_THUMB, ATTR_TRACK});
            if (a != null) {
                int thumbRes = a.getResourceId(0, 0);
                int trackRes = a.getResourceId(1, 0);
                a.recycle();
                if (thumbRes == 0) {
                    thumbRes = attrs.getAttributeResourceValue(
                            "http://schemas.android.com/apk/res/android", "thumb", 0);
                }
                if (trackRes == 0) {
                    trackRes = attrs.getAttributeResourceValue(
                            "http://schemas.android.com/apk/res/android", "track", 0);
                }
                if (thumbRes != 0) setThumbDrawable(thumbRes);
                if (trackRes != 0) setTrackDrawable(trackRes);
                if (mThumbDrawable != null) {
                }
            }
        }
    }

    public void setThumbDrawable(Drawable thumb) {
        mThumbDrawable = thumb;
        requestLayout();
    }

    public void setThumbDrawable(int resId) {
        mThumbResource = resId;
        mThumbDrawable = resId == 0 ? null : getContext().getDrawable(resId);
        requestLayout();
    }

    public Drawable getThumbDrawable() {
        return mThumbDrawable;
    }

    public void setTrackDrawable(Drawable track) {
        mTrackDrawable = track;
        requestLayout();
    }

    public void setTrackDrawable(int resId) {
        mTrackResource = resId;
        mTrackDrawable = resId == 0 ? null : getContext().getDrawable(resId);
        requestLayout();
    }

    public Drawable getTrackDrawable() {
        return mTrackDrawable;
    }

    public void setTextOn(CharSequence textOn) {
        mTextOn = textOn == null ? "" : textOn;
    }

    public CharSequence getTextOn() {
        return mTextOn;
    }

    public void setTextOff(CharSequence textOff) {
        mTextOff = textOff == null ? "" : textOff;
    }

    public CharSequence getTextOff() {
        return mTextOff;
    }

    public void setShowText(boolean showText) {
        mShowText = showText;
    }

    public boolean getShowText() {
        return mShowText;
    }

    private float density() {
        float density = 1f;
        if (getContext() != null && getContext().getResources() != null) {
            density = getContext().getResources().getDisplayMetrics().density;
        }
        if (density <= 0f) density = 1f;
        return density;
    }

    /** AOSP Switch：switchWidth = max(minWidth, 2 * thumbWidth)。 */
    @Override
    protected int getExtraContentWidth() {
        float density = density();
        int switchWidth = Math.round(46.5f * density);
        if (mShowText) {
            int textWidth = 0;
            if (mTextOn != null) textWidth = Math.max(textWidth, (int) getPaint().measureText(mTextOn.toString()));
            if (mTextOff != null) textWidth = Math.max(textWidth, (int) getPaint().measureText(mTextOff.toString()));
            if (textWidth > 0) switchWidth = Math.max(switchWidth, textWidth);
        }
        if (mThumbDrawable != null) {
            int thumbWidth = mThumbDrawable.getIntrinsicWidth();
            if (thumbWidth > 0) switchWidth = Math.max(switchWidth, 2 * thumbWidth);
        }
        return switchWidth;
    }

    /** AOSP Switch：switchHeight = max(trackHeight, thumbHeight)。 */
    @Override
    protected int getExtraContentHeight() {
        float density = density();
        int switchHeight = Math.round(27f * density);
        if (mTrackDrawable != null) {
            int trackHeight = mTrackDrawable.getIntrinsicHeight();
            if (trackHeight > 0) switchHeight = Math.max(switchHeight, trackHeight);
        }
        if (mThumbDrawable != null) {
            int thumbHeight = mThumbDrawable.getIntrinsicHeight();
            if (thumbHeight > 0) switchHeight = Math.max(switchHeight, thumbHeight);
        }
        return switchHeight;
    }

    public void setThumbTintList(Object tint) {
    }

    public void setTrackTintList(Object tint) {
    }
}
