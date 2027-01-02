package android.widget;

import android.content.Context;
import android.graphics.drawable.ColorDrawable;
import android.util.AttributeSet;

/**
 * Guest 侧 android.widget.EditText（lib owner）。
 *
 * <p>继承 TextView 的文本状态面，只补可编辑相关状态。真正的输入控件由 UI 桥接
 * 在宿主侧物化（scene_protocol 的 IsEditableView 按类名后缀识别 EditText）。
 */
public class EditText extends TextView {

    /** 平台文本框背景的固有高度（45dp），按密度换算成像素后缓存。 */
    private int mMinHeightPx = -1;
    private int mInputType;
    private boolean mSingleLine;
    private boolean mEnabled = true;

    public EditText(Context context) {
        super(context);
        applyDefaultTextColor(null);
    }

    @Override
    public void setHint(int resid) {
        super.setHint(resid);
    }

    public EditText(Context context, AttributeSet attrs) {
        super(context, attrs);
        applyDefaultTextColor(attrs);
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr) {
        super(context, attrs, defStyleAttr);
        applyDefaultTextColor(attrs);
    }

    public EditText(Context context, AttributeSet attrs, int defStyleAttr, int defStyleRes) {
        super(context, attrs, defStyleAttr, defStyleRes);
        applyDefaultTextColor(attrs);
    }

    /** 输入框的主题默认文本色（直装实测 #202020，区别于普通 TextView 的 #717272）。 */
    private static boolean hasExplicitBackground(AttributeSet attrs) {
        if (attrs == null) return false;
        try {
            android.util.AttributeSet set = attrs;
            int count = set.getAttributeCount();
            for (int i = 0; i < count; i++) {
                if (set.getAttributeNameResource(i) == 0x010100d4) {
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return false;
    }

    private void applyDefaultTextColor(AttributeSet attrs) {
        // AOSP Widget.EditText 默认 textAppearance 走 textAppearanceMedium(Inverse)，
        // DeviceDefault/Material 的 medium 为 18sp；普通 TextView 缺省是 14sp。
        // XML 显式 android:textSize 会在 inflate 阶段随后覆盖此默认值。
        android.util.DisplayMetrics metrics = getResources() == null
                ? null : getResources().getDisplayMetrics();
        if (metrics != null) {
            float scaledDensity = metrics.scaledDensity > 0f
                    ? metrics.scaledDensity : metrics.density;
            if (scaledDensity > 0f) {
                setTextSize(android.util.TypedValue.COMPLEX_UNIT_PX, 18f * scaledDensity);
            }
        }
        int textColor = 0;
        int controlColor = 0;
        android.content.Context context = getContext();
        if (context != null) {
            textColor = android.content.VmContext.themeStyleColorAttribute(
                    context, android.R.attr.editTextStyle,
                    android.R.attr.textAppearance, android.R.attr.textColor, 0);
            controlColor = android.content.VmContext.themeColorAttribute(
                    context, android.R.attr.colorControlNormal);
        }
        setTextColor(textColor != 0 ? textColor : 0xFF202020);
        // XML 显式 android:background（如 @drawable/editbox_background）时，
        // 背景自身决定 padding 与绘制；不套用平台默认背景的 tint/内距。
        final boolean explicitBackground = hasExplicitBackground(attrs);
        if (!explicitBackground && controlColor != 0) {
            setBackgroundTintList(
                    android.content.res.ColorStateList.valueOf(controlColor));
        }
        // AOSP 的 EditText 由主题 editTextStyle 提供非 null 背景（9-patch/ripple）。
        // 运行时主题未携带该 drawable 时补一个透明 ColorDrawable，保证
        // View.getBackground() 对 EditText 恒非 null（RN 的 underlineColorAndroid
        // 等属性 setter 直接对 getBackground() 调 getConstantState/setColorFilter）。
        if (!explicitBackground && getBackground() == null) {
            setBackground(new ColorDrawable(0));
            mPlatformDefaultBackground = true;
            android.content.res.Resources resources = getResources();
            float density = resources == null
                    ? 3.0f : resources.getDisplayMetrics().density;
            if (density <= 0f) density = 1f;
            // 平台 edit_text_material 背景的 content inset：左右 4dp、上 14dp、下 12dp。
            setPadding(Math.round(4f * density), Math.round(14f * density),
                    Math.round(4f * density), Math.round(12f * density));
        }
    }

    /**
     * 量测：在 TextView 的文本度量之上补平台文本框的高度下限。
     *
     * <p>AOSP 的 EditText 高度来自主题背景 9-patch（实测平台默认文本框
     * 45dp，420dpi 下 118px），文本只占中间一行。guest 侧没有背景 drawable，
     * TextView.onMeasure 只按一行字高算，字段会被压扁、下划线紧贴文字。
     * 这里按 45dp 兜住下限，对齐平台默认主题的实际测量高度。
     *
     * <p>但 XML 显式写了内距时直装并不套这个下限：组件实验室的
     * MultiAutoCompleteTextView（padding 6dp + 14sp）直装 98px = 36 + 62，
     * 套 48dp 下限会变成 144px，整段布局比直装高 46px。因此只有"无显式内距"
     * 时才补下限。
     */
    @Override
    protected void onMeasure(int widthMeasureSpec, int heightMeasureSpec) {
        super.onMeasure(widthMeasureSpec, heightMeasureSpec);
        if (getPaddingTop() + getPaddingBottom() > 0) return;
        if (mMinHeightPx < 0) {
            android.content.res.Resources resources = getResources();
            float density = resources == null
                    ? 3.0f : resources.getDisplayMetrics().density;
            mMinHeightPx = (int) (45 * density + 0.5f);
        }
        if (getMeasuredHeight() >= mMinHeightPx) return;
        final int heightMode = MeasureSpec.getMode(heightMeasureSpec);
        final int heightSize = MeasureSpec.getSize(heightMeasureSpec);
        int height = mMinHeightPx;
        if (heightMode == MeasureSpec.AT_MOST) {
            height = Math.min(height, heightSize);
        } else if (heightMode == MeasureSpec.EXACTLY) {
            height = heightSize;
        }
        setMeasuredDimension(getMeasuredWidth(), Math.max(height, getMeasuredHeight()));
    }

    /**
     * AOSP EditText 把 getText() 收窄为 Editable（API 28+ Build 检查走这里）；
     * android.jar 的 EditText 也声明了 Editable getText()，因此 API stub 层会
     * 给 lib 的 EditText 补一个返回 null 的 Editable getText() 桩，覆盖掉
     * TextView.getText() 的 Java 实现（AppCompatEditText.getText() 直接调用
     * super.getText() 得到 null，GlobalPhoneEditText.getNumber() 随即 NPE）。
     * 这里补上真正的 Editable 返回，避免 stub 遮蔽继承实现。
     */
    @Override
    public android.text.Editable getText() {
        CharSequence text = super.getText();
        if (text instanceof android.text.Editable) {
            return (android.text.Editable) text;
        }
        return new android.text.SpannableStringBuilder(text == null ? "" : text.toString());
    }

    public void setSingleLine(boolean singleLine) {
        mSingleLine = singleLine;
    }

    public void setSingleLine() {
        mSingleLine = true;
    }

    public boolean isSingleLine() {
        return mSingleLine;
    }

    @Override
    public void setEnabled(boolean enabled) {
        mEnabled = enabled;
    }

    @Override
    public boolean isEnabled() {
        return mEnabled;
    }

    @Override
    public void setSelection(int index) {
        super.setSelection(index);
    }

    @Override
    public int getSelectionStart() {
        return super.getSelectionStart();
    }

    @Override
    public int getSelectionEnd() {
        return super.getSelectionEnd();
    }

    @Override
    public void extendSelection(int index) {
        super.extendSelection(index);
    }

    public void setCursorVisible(boolean visible) {
    }
}
