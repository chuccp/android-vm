package android.text.style;

import android.text.TextPaint;

/**
 * AOSP android.text.style.CharacterStyle：影响字符外观的 span 基类。
 *
 * <p>{@link #updateDrawState(TextPaint)} 由文本绘制路径在绘制该 span 覆盖的区间前调用；
 * VM 侧的等价面是 UI 桥的 span 快照（{@code EncodeTextSpans}），两者共同保证
 * 颜色/字号/删除线等区间样式能到渲染层。
 */
public abstract class CharacterStyle implements UpdateAppearance {

    public abstract void updateDrawState(TextPaint tp);

    public CharacterStyle getUnderlying() {
        return this;
    }
}
