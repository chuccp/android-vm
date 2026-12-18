package android.text.style;

import android.content.Context;
import android.content.res.ColorStateList;
import android.os.Parcel;
import android.text.ParcelableSpan;
import android.text.TextPaint;

/**
 * AOSP android.text.style.TextAppearanceSpan：按 style 资源套用文字外观。
 *
 * <p>VM 侧没有可用的 style 资源解析面（{@code obtainStyledAttributes} 只覆盖本 VM
 * 支持的属性面），因此这里保留 AOSP 的构造与 getter 签名，度量/绘制面为空实现：
 * 不伪造未解析到的颜色/字号。
 */
public class TextAppearanceSpan extends MetricAffectingSpan implements ParcelableSpan {

    private final String mFamily;
    private final int mTextSize;
    private final ColorStateList mTextColor;
    private final ColorStateList mLinkTextColor;
    private final int mTextStyle;

    public TextAppearanceSpan(Context context, int appearance) {
        this(context, appearance, -1);
    }

    public TextAppearanceSpan(Context context, int appearance, int colorList) {
        mFamily = null;
        mTextSize = -1;
        mTextColor = null;
        mLinkTextColor = null;
        mTextStyle = 0;
    }

    public TextAppearanceSpan(String family, int style, int size, ColorStateList color,
                              ColorStateList linkColor) {
        mFamily = family;
        mTextStyle = style;
        mTextSize = size;
        mTextColor = color;
        mLinkTextColor = linkColor;
    }

    public TextAppearanceSpan(Parcel src) {
        mFamily = src != null ? src.readString() : null;
        mTextStyle = src != null ? src.readInt() : 0;
        mTextSize = src != null ? src.readInt() : -1;
        mTextColor = null;
        mLinkTextColor = null;
    }

    public String getFamily() {
        return mFamily;
    }

    public int getTextStyle() {
        return mTextStyle;
    }

    public int getTextSize() {
        return mTextSize;
    }

    public ColorStateList getTextColor() {
        return mTextColor;
    }

    public ColorStateList getLinkTextColor() {
        return mLinkTextColor;
    }

    @Override
    public void updateDrawState(TextPaint ds) {
        if (ds == null) return;
        if (mTextColor != null) {
            try {
                ds.setColor(mTextColor.getDefaultColor());
            } catch (RuntimeException ignored) {
            }
        }
        if (mLinkTextColor != null) {
            try {
                ds.linkColor = mLinkTextColor.getDefaultColor();
            } catch (RuntimeException ignored) {
            }
        }
    }

    @Override
    public void updateMeasureState(TextPaint paint) {
        if (paint == null) return;
        if (mTextSize > 0) paint.setTextSize(mTextSize);
    }

    @Override
    public int getSpanTypeId() {
        return 17;
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        if (dest == null) return;
        dest.writeString(mFamily);
        dest.writeInt(mTextStyle);
        dest.writeInt(mTextSize);
    }
}
