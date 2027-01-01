package android.graphics.fonts;

import java.util.ArrayList;
import java.util.List;

/**
 * Guest 侧 android.graphics.fonts.FontVariationAxis（AOSP 公开面补齐）。
 *
 * <p>按 AOSP 文本格式解析可变字体轴设置；未包含轴时返回空数组。
 */
public final class FontVariationAxis {
    private final String mTag;
    private final float mStyleValue;

    public FontVariationAxis() {
        this.mTag = "";
        this.mStyleValue = 0.0f;
    }

    public FontVariationAxis(String tag, float styleValue) {
        this.mTag = tag != null ? tag : "";
        this.mStyleValue = styleValue;
    }

    public String getTag() {
        return mTag;
    }

    public float getStyleValue() {
        return mStyleValue;
    }

    @Override
    public String toString() {
        return "'" + mTag + "' " + mStyleValue;
    }

    public static FontVariationAxis[] fromFontVariationSettings(String settings) {
        if (settings == null) return null;
        String text = settings.trim();
        if (text.isEmpty()) return new FontVariationAxis[0];
        List<FontVariationAxis> axes = new ArrayList<>();
        int index = 0;
        final int length = text.length();
        while (index < length) {
            while (index < length && (text.charAt(index) == ' ' || text.charAt(index) == ',')) index++;
            if (index >= length) break;
            if (text.charAt(index) != '\'') return null;
            int endQuote = text.indexOf('\'', index + 1);
            if (endQuote < 0) return null;
            String tag = text.substring(index + 1, endQuote);
            if (tag.length() != 4) return null;
            index = endQuote + 1;
            while (index < length && text.charAt(index) == ' ') index++;
            int valueStart = index;
            while (index < length && text.charAt(index) != ',' && text.charAt(index) != ' ') index++;
            if (valueStart == index) return null;
            float value;
            try {
                value = Float.parseFloat(text.substring(valueStart, index));
            } catch (NumberFormatException e) {
                return null;
            }
            axes.add(new FontVariationAxis(tag, value));
            while (index < length && text.charAt(index) == ' ') index++;
            if (index < length && text.charAt(index) != ',') return null;
        }
        return axes.toArray(new FontVariationAxis[0]);
    }

    public static String toFontVariationSettings(FontVariationAxis[] axes) {
        if (axes == null) return null;
        StringBuilder builder = new StringBuilder();
        for (int i = 0; i < axes.length; i++) {
            if (i != 0) builder.append(", ");
            FontVariationAxis axis = axes[i];
            builder.append('\'').append(axis.mTag).append("' ")
                    .append(axis.mStyleValue);
        }
        return builder.toString();
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof FontVariationAxis)) return false;
        FontVariationAxis axis = (FontVariationAxis) other;
        return mTag.equals(axis.mTag)
                && Float.compare(mStyleValue, axis.mStyleValue) == 0;
    }

    @Override
    public int hashCode() {
        return mTag.hashCode() * 31 + Float.floatToIntBits(mStyleValue);
    }
}
