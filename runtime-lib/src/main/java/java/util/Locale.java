package java.util;

/**
 * Guest 侧 java.util.Locale（lib owner）。
 *
 * <p>按 AOSP 公开面提供语言/国家/变体三元组、常用常量与 equals/hashCode/toString；
 * 默认 Locale 固定为 ROOT（VM 没有系统语言状态可查，不伪造宿主 Locale）。
 */
public final class Locale {

    public static final Locale ROOT = new Locale("", "", "");

    public static final Locale ENGLISH = new Locale("en", "", "");

    public static final Locale US = new Locale("en", "US", "");

    public static final Locale CHINA = new Locale("zh", "CN", "");

    public static final Locale CHINESE = new Locale("zh", "", "");

    private final String language;
    private final String country;
    private final String variant;

    public Locale(String language) {
        this(language, "", "");
    }

    public Locale(String language, String country) {
        this(language, country, "");
    }

    public Locale(String language, String country, String variant) {
        this.language = language == null ? "" : language;
        this.country = country == null ? "" : country;
        this.variant = variant == null ? "" : variant;
    }

    public static Locale getDefault() {
        return ROOT;
    }

    public static void setDefault(Locale locale) {
        // VM 侧没有系统语言状态；保留接口形态，不改全局默认。
    }

    public String getLanguage() {
        return language;
    }

    public String getCountry() {
        return country;
    }

    public String getVariant() {
        return variant;
    }

    public String getISO3Language() {
        return language;
    }

    public String getISO3Country() {
        return country;
    }

    public boolean isOpaque() {
        return true;
    }

    public String toLanguageTag() {
        StringBuilder out = new StringBuilder(language);
        if (country.length() > 0) {
            out.append('-').append(country);
        }
        return out.toString();
    }

    public static Locale forLanguageTag(String tag) {
        if (tag == null || tag.length() == 0) return ROOT;
        int dash = -1;
        for (int i = 0; i < tag.length(); i++) {
            if (tag.charAt(i) == '-') {
                dash = i;
                break;
            }
        }
        if (dash < 0) return new Locale(tag);
        return new Locale(tag.substring(0, dash), tag.substring(dash + 1));
    }

    @Override
    public String toString() {
        if (language.length() == 0 && country.length() == 0 && variant.length() == 0) {
            return "und";
        }
        StringBuilder out = new StringBuilder(language);
        if (country.length() > 0) out.append('_').append(country);
        if (variant.length() > 0) out.append('_').append(variant);
        return out.toString();
    }

    @Override
    public boolean equals(Object obj) {
        if (this == obj) return true;
        if (!(obj instanceof Locale)) return false;
        Locale other = (Locale) obj;
        return language.equals(other.language)
                && country.equals(other.country)
                && variant.equals(other.variant);
    }

    @Override
    public int hashCode() {
        return language.hashCode() ^ country.hashCode() ^ variant.hashCode();
    }
}
