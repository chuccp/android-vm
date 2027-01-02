package android.graphics;

import android.content.res.AssetManager;
import android.graphics.fonts.Font;
import android.graphics.fonts.FontFamily;
import android.graphics.fonts.FontStyle;
import android.util.Pair;

import java.io.File;
import java.io.FileDescriptor;

/**
 * 字体（AOSP android.graphics.Typeface 公开面；§31.7 C 档 lib）。
 *
 * <p>字体解析/回退链由宿主真 Android 字体栈承接（VmHostFonts 桥 -> 宿主
 * FontBridge/Typeface）；本类保留 AOSP API 形状与风格态，句柄 0 = 平台默认
 * 字体。桥不可用（桌面单测）时句柄保持 0，Paint 侧回落网格度量。
 */
public class Typeface {
    public static final int NORMAL = 0;
    public static final int BOLD = 1;
    public static final int ITALIC = 2;
    public static final int BOLD_ITALIC = 3;

    private static Typeface sDefaultTypeface;
    // AOSP Typeface.create 返回共享/缓存实例：这里按 (family, style) 缓存，
    // 避免 TextView.setTypeface/measure 热路径反复跨宿主桥接创建字体句柄。
    private Typeface[] mDerivedCache;
    private static final Typeface[] sNullFamilyCache = new Typeface[4];
    private static final java.util.HashMap<String, Typeface> sNamedCache =
            new java.util.HashMap<String, Typeface>();
    private static java.util.List<FontFamily> sDefaultFontFamilies;
    private static java.util.List<FontFamily> sFallbackFontFamilies;

    public static final Typeface DEFAULT = new Typeface();
    public static final Typeface DEFAULT_BOLD = create(DEFAULT, BOLD);
    public static final Typeface SANS_SERIF = create("sans-serif", NORMAL);
    public static final Typeface SERIF = create("serif", NORMAL);
    public static final Typeface MONOSPACE = create("monospace", NORMAL);

    static {
        sDefaultTypeface = DEFAULT;
    }

    private final int mStyle;
    private final long mNativeHandle;
    /** 自定义字体文件路径（createFromAsset/createFromFile 的材料化落盘路径；默认 null）。 */
    private final String mFontFile;
    /** 字族名（供场景快照还原程序化 setTypeface 的 medium/light 等字重）。 */
    private final String mFamilyName;

    public Typeface() {
        this(0, 0L, null, "sans-serif");
    }

    private Typeface(int style, long nativeHandle) {
        this(style, nativeHandle, null, "sans-serif");
    }

    private Typeface(int style, long nativeHandle, String fontFile) {
        this(style, nativeHandle, fontFile, "sans-serif");
    }

    private Typeface(int style, long nativeHandle, String fontFile, String familyName) {
        this.mStyle = style;
        this.mNativeHandle = nativeHandle;
        this.mFontFile = fontFile;
        this.mFamilyName = familyName == null ? "" : familyName;
    }

    public Typeface(AssetManager assetMgr, String path) {
        this(0, 0L);
    }

    public Typeface(FileDescriptor fd) {
        this(0, 0L);
    }

    public Typeface(FontFamily family) {
        this(0, handleFromFamily(family, 0), fontFileFromFamily(family));
    }

    private static String fontFileFromFamily(FontFamily family) {
        Font first = family != null ? family.getFirstFont() : null;
        File file = first != null ? first.getFile() : null;
        return file != null ? file.getAbsolutePath() : null;
    }

    private static long handleFromFamily(FontFamily family, int style) {
        if (family == null || !VmHostFonts.available()) return 0L;
        Font first = family.getFirstFont();
        if (first != null && first.getResourceId() != 0) {
            long h = VmHostFonts.createFromResource(first.getResourceId(), style);
            if (h != 0) return h;
        }
        if (first != null) {
            File file = first.getFile();
            if (file != null) {
                String path = file.getAbsolutePath();
                if (!path.isEmpty()) {
                    long h = VmHostFonts.createFromFile(path, style);
                    if (h != 0) return h;
                }
            }
        }
        return VmHostFonts.createFromFamily(null, style);
    }

    /** 宿主字体句柄（0 = 平台默认字体；materializer/ViewModel 诊断面）。 */
    public long nativeHandle() {
        return this.mNativeHandle;
    }

    /** 家族内风格化创建（AOSP create(Typeface,int) 语义：风格参数，非回退）。 */
    public static Typeface create(Typeface family, int style) {
        int s = style & BOLD_ITALIC;
        if (family == null) {
            Typeface cached = sNullFamilyCache[s];
            if (cached != null) return cached;
            long h0 = VmHostFonts.available() ? VmHostFonts.createFromFamily(null, s) : 0L;
            Typeface created = new Typeface(s, h0, null);
            sNullFamilyCache[s] = created;
            return created;
        }
        Typeface[] cache = family.mDerivedCache;
        if (cache == null) {
            cache = new Typeface[4];
            family.mDerivedCache = cache;
        } else if (cache[s] != null) {
            return cache[s];
        }
        long h = 0L;
        if (VmHostFonts.available()) {
            if (family.mNativeHandle != 0) {
                h = VmHostFonts.restyle(family.mNativeHandle, s);
            }
            if (h == 0L) {
                Typeface nullCached = sNullFamilyCache[s];
                h = nullCached != null ? nullCached.mNativeHandle
                        : VmHostFonts.createFromFamily(null, s);
            }
        }
        Typeface result;
        if (family.mStyle == s && family.mNativeHandle == h) {
            result = family;
        } else {
            result = new Typeface(s, h, family.mFontFile, family.mFamilyName);
        }
        cache[s] = result;
        return result;
    }

    public static Typeface create(Typeface family, int style, boolean isBold) {
        return create(family, style);
    }

    /** 按 familyName 创建（宿主 Typeface.create(family, style)）。 */
    public static Typeface create(String familyName, int style) {
        int s = style & BOLD_ITALIC;
        String key = (familyName == null ? "" : familyName) + "#" + s;
        synchronized (sNamedCache) {
            Typeface cached = sNamedCache.get(key);
            if (cached != null) return cached;
        }
        long h = VmHostFonts.available()
                ? VmHostFonts.createFromFamily(familyName, s) : 0L;
        Typeface tf = new Typeface(s, h, null, familyName == null ? "sans-serif" : familyName);
        synchronized (sNamedCache) {
            Typeface prev = sNamedCache.get(key);
            if (prev != null) return prev;
            sNamedCache.put(key, tf);
        }
        return tf;
    }

    public static Typeface createFromAsset(AssetManager assetMgr, String path) {
        if (assetMgr == null || path == null || path.isEmpty()) {
            throw new RuntimeException("Font asset not found: " + path);
        }
        String file = VmHostFonts.materializeAssetFont(path);
        if (file == null || file.isEmpty()) {
            throw new RuntimeException("Font asset not found: " + path);
        }
        long h = VmHostFonts.available() ? VmHostFonts.createFromFile(file, 0) : 0L;
        Typeface tf = new Typeface(0, h, file);
        sAssetCache.put(path, tf);
        return tf;
    }

    private static final java.util.HashMap<String, Typeface> sAssetCache =
            new java.util.HashMap<String, Typeface>();

    public static Typeface createFromFile(File file) {
        return file != null ? createFromFile(file.getAbsolutePath()) : create((String) null, 0);
    }

    public static Typeface createFromFile(String path) {
        if (path == null) return new Typeface(0, 0L, null);
        long h = VmHostFonts.available() ? VmHostFonts.createFromFile(path, 0) : 0L;
        return new Typeface(0, h, path);
    }

    public static Typeface defaultFromStyle(int style) {
        switch (style & BOLD_ITALIC) {
            case BOLD:
                return DEFAULT_BOLD;
            case ITALIC:
            case BOLD_ITALIC:
                return create(DEFAULT, style);
            default:
                return DEFAULT;
        }
    }

    public int getStyle() {
        return this.mStyle;
    }

    public int getWeight() {
        return (this.mStyle & BOLD) != 0 ? FontStyle.FONT_WEIGHT_BOLD
                : FontStyle.FONT_WEIGHT_NORMAL;
    }

    public final String getSystemFontFamilyName() {
        return null;
    }

    /** AOSP hidden test seam：切换默认/回退字族并返回旧值。 */
    public static Pair<java.util.List<FontFamily>, java.util.List<FontFamily>>
            changeDefaultFontForTest(java.util.List<FontFamily> defaultFontFamilies,
                                     java.util.List<FontFamily> fallbackFontFamilies) {
        java.util.List<FontFamily> oldDefault = sDefaultFontFamilies;
        java.util.List<FontFamily> oldFallback = sFallbackFontFamilies;
        sDefaultFontFamilies = defaultFontFamilies;
        sFallbackFontFamilies = fallbackFontFamilies;
        return new Pair<>(oldDefault, oldFallback);
    }

    public boolean isBold() {
        return (this.mStyle & BOLD) != 0;
    }

    public boolean isItalic() {
        return (this.mStyle & ITALIC) != 0;
    }

    @Override
    public boolean equals(Object o) {
        if (this == o) return true;
        if (!(o instanceof Typeface)) return false;
        Typeface t = (Typeface) o;
        return this.mStyle == t.mStyle && this.mNativeHandle == t.mNativeHandle;
    }

    @Override
    public int hashCode() {
        return this.mStyle * 31 + (int) (this.mNativeHandle ^ (this.mNativeHandle >>> 32));
    }

    /** 字族构建器（AOSP Typeface.Builder 面）。 */
    public static final class Builder {
        private int mWeight = FontStyle.FONT_WEIGHT_NORMAL;
        private boolean mItalic;
        private String mPath;
        private AssetManager mAssetManager;
        private String mAssetPath;

        public Builder(File file) {
            this.mPath = file != null ? file.getAbsolutePath() : null;
        }

        public Builder(FileDescriptor fd) {
        }

        public Builder(String path) {
            this.mPath = path;
        }

        public Builder(AssetManager assetManager, String path) {
            this.mAssetManager = assetManager;
            this.mAssetPath = path;
        }

        public Builder setWeight(int weight) {
            this.mWeight = weight;
            return this;
        }

        public Builder setItalic(boolean italic) {
            this.mItalic = italic;
            return this;
        }

        public Builder setFontVariationSettings(String fontVariationSettings) {
            return this;
        }

        public Builder setFontVariationSettings(
                android.graphics.fonts.FontVariationAxis[] axes) {
            return this;
        }

        public Builder setTtcIndex(int ttcIndex) {
            return this;
        }

        public Builder setFallback(Typeface fallback) {
            return this;
        }

        public Typeface build() {
            int style = (this.mWeight >= FontStyle.FONT_WEIGHT_BOLD ? BOLD : 0)
                    | (this.mItalic ? ITALIC : 0);
            String path = this.mPath;
            if (path == null && this.mAssetPath != null && !this.mAssetPath.isEmpty()) {
                String materialized = VmHostFonts.materializeAssetFont(this.mAssetPath);
                if (materialized != null && !materialized.isEmpty()) {
                    path = materialized;
                }
            }
            if (path != null && VmHostFonts.available()) {
                long h = VmHostFonts.createFromFile(path, style);
                if (h != 0) return new Typeface(style, h, path);
            }
            if (this.mAssetPath != null && this.mAssetManager != null) {
                Typeface fromAsset = createFromAsset(this.mAssetManager, this.mAssetPath);
                if (fromAsset != null) {
                    if (style != 0 && fromAsset.mNativeHandle != 0) {
                        long h = VmHostFonts.restyle(fromAsset.mNativeHandle, style);
                        if (h != 0) return new Typeface(style, h, fromAsset.mFontFile);
                    }
                    return fromAsset;
                }
            }
            return create((String) null, style);
        }
    }

    /** 自定义回退构建器（AOSP Typeface.CustomFallbackBuilder 面）。 */
    public static final class CustomFallbackBuilder {
        private final FontFamily mFamily;
        private int mStyle;

        public CustomFallbackBuilder(FontFamily baseFont) {
            this.mFamily = baseFont;
        }

        public CustomFallbackBuilder setStyle(FontStyle fontStyle) {
            if (fontStyle != null) {
                this.mStyle = (fontStyle.getWeight() >= FontStyle.FONT_WEIGHT_BOLD ? BOLD : 0)
                        | (fontStyle.isItalic() ? ITALIC : 0);
            }
            return this;
        }

        public Typeface build() {
            long h = handleFromFamily(this.mFamily, this.mStyle);
            return new Typeface(this.mStyle, h, null);
        }
    }
}
