package android.graphics.fonts;

import android.content.res.Resources;

import java.io.File;
import java.nio.ByteBuffer;
import java.util.Arrays;

/**
 * android.graphics.fonts.Font（AOSP 公开面）。
 *
 * <p>字体文件、可变字体轴与风格态由宿主字体栈/系统字体表提供；Builder 覆盖
 * 资源字体、文件字体与字节缓冲创建路径。
 */
public final class Font {
    public static final int SLANT_UPRIGHT = 0;
    public static final int SLANT_ITALIC = 1;

    private final int mWeight;
    private final int mSlant;
    private final int mTtcIndex;
    private final FontStyle mStyle;
    private final int mResourceId;
    private final String mFilePath;
    private final FontVariationAxis[] mAxes;

    private Font(int weight, int slant, int ttcIndex, int resourceId) {
        this(weight, slant, ttcIndex, resourceId, null, null);
    }

    private Font(int weight, int slant, int ttcIndex, int resourceId,
                 String filePath, FontVariationAxis[] axes) {
        this.mWeight = weight;
        this.mSlant = slant;
        this.mTtcIndex = ttcIndex;
        this.mStyle = new FontStyle(weight, slant);
        this.mResourceId = resourceId;
        this.mFilePath = filePath;
        this.mAxes = axes != null ? axes.clone() : new FontVariationAxis[0];
    }

    static Font createSystemFont(String path, int weight, int slant, int ttcIndex,
                                 FontVariationAxis[] axes) {
        return new Font(weight, slant, ttcIndex, 0, path, axes);
    }

    /** APK font 资源 id（0 = 非资源字体；Typeface 桥据此交宿主解析）。 */
    public int getResourceId() {
        return mResourceId;
    }

    public FontStyle getStyle() {
        return mStyle;
    }

    public String getPostScriptName() {
        return "sans-serif";
    }

    public int getTtcIndex() {
        return mTtcIndex;
    }

    public int getWeight() {
        return mWeight;
    }

    public int getSlant() {
        return mSlant;
    }

    public File getFile() {
        return mFilePath != null && !mFilePath.isEmpty() ? new File(mFilePath) : null;
    }

    public FontVariationAxis[] getAxes() {
        return mAxes.length == 0 ? new FontVariationAxis[0] : mAxes.clone();
    }

    public int getSourceIdentifier() {
        return mResourceId;
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof Font)) return false;
        Font font = (Font) other;
        if (mWeight != font.mWeight || mSlant != font.mSlant
                || mTtcIndex != font.mTtcIndex || mResourceId != font.mResourceId) {
            return false;
        }
        String a = mFilePath == null ? "" : mFilePath;
        String b = font.mFilePath == null ? "" : font.mFilePath;
        return a.equals(b) && Arrays.equals(mAxes, font.mAxes);
    }

    @Override
    public int hashCode() {
        int h = 31 * mWeight + mSlant;
        h = 31 * h + mTtcIndex;
        h = 31 * h + mResourceId;
        h = 31 * h + (mFilePath != null ? mFilePath.hashCode() : 0);
        return 31 * h + Arrays.hashCode(mAxes);
    }

    /** AOSP Font.Builder。 */
    public static final class Builder {
        private int mWeight = FontStyle.FONT_WEIGHT_NORMAL;
        private int mSlant = SLANT_UPRIGHT;
        private int mTtcIndex = 0;
        private int mResourceId = 0;
        private String mFilePath;
        private FontVariationAxis[] mAxes;

        public Builder(ByteBuffer buffer) {
        }

        public Builder(ByteBuffer buffer, File file, String ttcIndex) {
            if (file != null) {
                mFilePath = file.getAbsolutePath();
            }
            mTtcIndex = parseTtcIndex(ttcIndex);
        }

        public Builder(File path) {
            if (path != null) {
                mFilePath = path.getAbsolutePath();
            }
        }

        public Builder(File path, String ttcIndex) {
            if (path != null) {
                mFilePath = path.getAbsolutePath();
            }
            mTtcIndex = parseTtcIndex(ttcIndex);
        }

        public Builder(Font source) {
            if (source != null) {
                mWeight = source.mWeight;
                mSlant = source.mSlant;
                mTtcIndex = source.mTtcIndex;
                mResourceId = source.mResourceId;
                mFilePath = source.mFilePath;
                mAxes = source.getAxes();
            }
        }

        /** AOSP Font.Builder(Resources, int)：TypefaceCompatApi29Impl 资源字体链。 */
        public Builder(Resources res, int id) {
            mResourceId = id;
        }

        public Builder(Resources res, int id, int ttcIndex) {
            mResourceId = id;
            mTtcIndex = ttcIndex;
        }

        public Builder setWeight(int weight) {
            mWeight = weight;
            return this;
        }

        public Builder setSlant(int slant) {
            mSlant = slant;
            return this;
        }

        public Builder setTtcIndex(int ttcIndex) {
            mTtcIndex = ttcIndex;
            return this;
        }

        public Builder setFontVariationSettings(String variationSettings) {
            mAxes = FontVariationAxis.fromFontVariationSettings(variationSettings);
            if (mAxes == null) {
                mAxes = new FontVariationAxis[0];
            }
            return this;
        }

        public Builder setFontVariationSettings(FontVariationAxis[] axes) {
            mAxes = axes != null ? axes.clone() : new FontVariationAxis[0];
            return this;
        }

        public Font build() {
            return new Font(mWeight, mSlant, mTtcIndex, mResourceId, mFilePath, mAxes);
        }

        private static int parseTtcIndex(String ttcIndex) {
            if (ttcIndex == null || ttcIndex.isEmpty()) return 0;
            try {
                return Integer.parseInt(ttcIndex);
            } catch (NumberFormatException e) {
                return 0;
            }
        }
    }
}
