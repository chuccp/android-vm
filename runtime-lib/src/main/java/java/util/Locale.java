package java.util;

public final class Locale implements java.io.Serializable {
    private static final long serialVersionUID = -7300928230974199192L;
    public static final Locale FRENCH = new Locale("fr", "FR", "");
    public static final Locale GERMAN = new Locale("de", "DE", "");
    public static final Locale ITALIAN = new Locale("it", "IT", "");
    public static final Locale JAPANESE = new Locale("ja", "JP", "");
    public static final Locale KOREAN = new Locale("ko", "KR", "");
    public static final Locale CHINESE = new Locale("zh", "", "");
    public static final Locale ROOT = new Locale("", "", "");
    public static final Locale TRADITIONAL_CHINESE = new Locale("zh", "TW", "");
    public static final Locale SIMPLIFIED_CHINESE = new Locale("zh", "CN", "");
    public static final Locale FRANCE = new Locale("fr", "FR", "");
    public static final Locale GERMANY = new Locale("de", "DE", "");
    public static final Locale ITALY = new Locale("it", "IT", "");
    public static final Locale JAPAN = new Locale("ja", "JP", "JP");
    public static final Locale KOREA = new Locale("ko", "KR", "");
    public static final Locale CHINA = new Locale("zh", "CN", "");
    public static final Locale PRC = new Locale("zh", "CN", "");
    public static final Locale TAIWAN = new Locale("zh", "TW", "");
    public static final Locale UK = new Locale("en", "GB", "");
    public static final Locale US = new Locale("en", "US", "");
    public static final Locale CANADA = new Locale("en", "CA", "");
    public static final Locale CANADA_FRENCH = new Locale("fr", "CA", "");
    public static final Locale ENGLISH = new Locale("en", "", "");

    private static Locale defaultLocale = US;
    private static boolean defaultOverridden;
    private static volatile Locale cachedHostLocale;

    private final String language;
    private final String script;
    private final String country;
    private final String variant;
    /** BCP47 扩展串（如 "u-ca-chinese"）；无扩展为空串。 */
    private final String extensions;

    public Locale(String language, String country, String variant) {
        this(language, "", country, variant, "");
    }

    /** AOSP 同形：带 script 的四参构造（API 21+）。 */
    public Locale(String language, String script, String country, String variant) {
        this(language, script, country, variant, "");
    }

    private Locale(String language, String script, String country, String variant,
                   String extensions) {
        this.language = normalizeLanguage(language);
        this.script = normalizeScript(script);
        this.country = normalizeCountry(country);
        this.variant = variant == null ? "" : variant;
        this.extensions = extensions == null ? "" : extensions;
    }

    public Locale(String language, String country) {
        this(language, country, "");
    }

    public Locale(String language) {
        this(language, "", "");
    }

    public static Locale getDefault(Category category) {
        return getDefault();
    }

    public static void setDefault(Category category, Locale locale) {
        setDefault(locale);
    }

    public String getDisplayName(Locale locale) {
        return getDisplayName();
    }

    public String getDisplayLanguage(Locale locale) {
        return getDisplayLanguage();
    }

    public String getDisplayCountry(Locale locale) {
        return getDisplayCountry();
    }

    private static final String[] ISO_LANGUAGES = {
        "aa", "ab", "ae", "af", "ak", "am", "an", "ar", "as", "av", "ay", "az",
        "ba", "be", "bg", "bh", "bi", "bm", "bn", "bo", "br", "bs", "ca", "ce",
        "ch", "co", "cr", "cs", "cu", "cv", "cy", "da", "de", "dv", "dz", "ee",
        "el", "en", "eo", "es", "et", "eu", "fa", "ff", "fi", "fj", "fo", "fr",
        "fy", "ga", "gd", "gl", "gn", "gu", "gv", "ha", "he", "hi", "ho", "hr",
        "ht", "hu", "hy", "hz", "ia", "id", "ie", "ig", "ii", "ik", "in", "io",
        "is", "it", "iu", "iw", "ja", "ji", "jv", "jw", "ka", "kg", "ki", "kj",
        "kk", "kl", "km", "kn", "ko", "kr", "ks", "ku", "kv", "kw", "ky", "la",
        "lb", "lg", "li", "ln", "lo", "lt", "lu", "lv", "mg", "mh", "mi", "mk",
        "ml", "mn", "mo", "mr", "ms", "mt", "my", "na", "nb", "nd", "ne", "ng",
        "nl", "nn", "no", "nr", "nv", "ny", "oc", "oj", "om", "or", "os", "pa",
        "pi", "pl", "ps", "pt", "qu", "rm", "rn", "ro", "ru", "rw", "sa", "sc",
        "sd", "se", "sg", "sh", "si", "sk", "sl", "sm", "sn", "so", "sq", "sr",
        "ss", "st", "su", "sv", "sw", "ta", "te", "tg", "th", "ti", "tk", "tl",
        "tn", "to", "tr", "ts", "tt", "tw", "ty", "ug", "uk", "ur", "uz", "ve",
        "vi", "vo", "wa", "wo", "xh", "yi", "yo", "za", "zh", "zu"
    };

    private static final String[] ISO_COUNTRIES = {
        "AD", "AE", "AF", "AG", "AI", "AL", "AM", "AO", "AQ", "AR", "AS", "AT",
        "AU", "AW", "AX", "AZ", "BA", "BB", "BD", "BE", "BF", "BG", "BH", "BI",
        "BJ", "BL", "BM", "BN", "BO", "BQ", "BR", "BS", "BT", "BV", "BW", "BY",
        "BZ", "CA", "CC", "CD", "CF", "CG", "CH", "CI", "CK", "CL", "CM", "CN",
        "CO", "CR", "CU", "CV", "CW", "CX", "CY", "CZ", "DE", "DJ", "DK", "DM",
        "DO", "DZ", "EC", "EE", "EG", "EH", "ER", "ES", "ET", "FI", "FJ", "FK",
        "FM", "FO", "FR", "GA", "GB", "GD", "GE", "GF", "GG", "GH", "GI", "GL",
        "GM", "GN", "GP", "GQ", "GR", "GS", "GT", "GU", "GW", "GY", "HK", "HM",
        "HN", "HR", "HT", "HU", "ID", "IE", "IL", "IM", "IN", "IO", "IQ", "IR",
        "IS", "IT", "JE", "JM", "JO", "JP", "KE", "KG", "KH", "KI", "KM", "KN",
        "KP", "KR", "KW", "KY", "KZ", "LA", "LB", "LC", "LI", "LK", "LR", "LS",
        "LT", "LU", "LV", "LY", "MA", "MC", "MD", "ME", "MF", "MG", "MH", "MK",
        "ML", "MM", "MN", "MO", "MP", "MQ", "MR", "MS", "MT", "MU", "MV", "MW",
        "MX", "MY", "MZ", "NA", "NC", "NE", "NF", "NG", "NI", "NL", "NO", "NP",
        "NR", "NU", "NZ", "OM", "PA", "PE", "PF", "PG", "PH", "PK", "PL", "PM",
        "PN", "PR", "PS", "PT", "PW", "PY", "QA", "RE", "RO", "RS", "RU", "RW",
        "SA", "SB", "SC", "SD", "SE", "SG", "SH", "SI", "SJ", "SK", "SL", "SM",
        "SN", "SO", "SR", "SS", "ST", "SV", "SX", "SY", "SZ", "TC", "TD", "TF",
        "TG", "TH", "TJ", "TK", "TL", "TM", "TN", "TO", "TR", "TT", "TV", "TW",
        "TZ", "UA", "UG", "UM", "US", "UY", "UZ", "VA", "VC", "VE", "VG", "VI",
        "VN", "VU", "WF", "WS", "YE", "YT", "ZA", "ZM", "ZW"
    };

    /** AOSP 同形：ISO 639 语言代码全集（返回副本，防调用方修改内部表）。 */
    public static String[] getISOLanguages() {
        return ISO_LANGUAGES.clone();
    }

    /** AOSP 同形：ISO 3166 国家/地区代码全集。 */
    public static String[] getISOCountries() {
        return ISO_COUNTRIES.clone();
    }

    public static Locale[] getAvailableLocales() {
        return new Locale[] { getDefault(), US, CHINA, ROOT };
    }

    public static Locale getDefault() {
        if (defaultOverridden) return defaultLocale;
        Locale host = hostLocale();
        return host != null ? host : defaultLocale;
    }

    private static Locale hostLocale() {
        try {
            String language = android.content.VmContext.localeLanguage();
            if (language == null || language.isEmpty()) return null;
            String country = android.content.VmContext.localeCountry();
            if (country == null) country = "";
            String script = android.content.VmContext.localeScript();
            if (script == null) script = "";
            Locale cached = cachedHostLocale;
            if (cached != null && cached.language.equals(language)
                    && cached.country.equals(country) && cached.script.equals(script)) {
                return cached;
            }
            // 直装设备的系统 locale 是 ICU 解析后的标签（zh-CN -> zh-Hans-CN），
            // 宿主没带 script 时按 likely subtags 补全，否则繁简等流程会与直装分叉。
            if (script.isEmpty()) script = likelyScript(language, country);
            cached = new Locale(language, script, country, "");
            cachedHostLocale = cached;
            return cached;
        } catch (Throwable ignored) {
            return null;
        }
    }

    /**
     * ICU likely subtags 子集：只在系统 locale 需要 script 才能消歧的语言上补全，
     * 其余语言保持无 script（与直装 persist.sys.locale 的形态一致）。
     */
    private static String likelyScript(String language, String country) {
        if (language.equals("zh")) {
            return (country.equals("TW") || country.equals("HK") || country.equals("MO"))
                    ? "Hant" : "Hans";
        }
        if (language.equals("sr") || language.equals("bs") || language.equals("mn")
                || language.equals("kk") || language.equals("tg")) return "Cyrl";
        if (language.equals("az") || language.equals("uz") || language.equals("ms")) return "Latn";
        if (language.equals("pa")) return country.equals("PK") ? "Arab" : "Guru";
        if (language.equals("sd")) return country.equals("PK") ? "Arab" : "Deva";
        if (language.equals("ku") || language.equals("ug")) return "Arab";
        if (language.equals("yi")) return "Hebr";
        return "";
    }

    public static void setDefault(Locale locale) {
        if (locale == null) throw new NullPointerException("locale");
        defaultLocale = locale;
        defaultOverridden = true;
        // 应用级语言选择：通知 VM 资源查找（部分 Resources 的 Configuration 仍是
        // 设备 locale 时按应用语言匹配 config，避免高德工具箱等界面漏成英文）。
        try {
            android.content.VmContext.setAppLocale(
                    locale.getLanguage(), locale.getScript(), locale.getCountry());
        } catch (Throwable ignored) {
        }
    }

    /**
     * BCP47 语言标签解析（AOSP 口径）：language[-extlang][-script][-region]
     * [-variant]*[-extension]*[-x-privateuse]；整串不合法时返回 ROOT。
     * 旧实现把 4 字母 script 当成 variant 丢弃，zh-Hans/zh-Hant 因此全部退化成
     * 仅有语言+地区，繁简判断与直装分叉。
     */
    public static Locale forLanguageTag(String tag) {
        if (tag == null) throw new NullPointerException("languageTag");
        String trimmed = tag.trim();
        if (trimmed.isEmpty()) return ROOT;
        String[] parts = trimmed.split("-", -1);
        int index = 0;
        String language = "";
        String script = "";
        String country = "";
        StringBuilder variants = new StringBuilder();
        StringBuilder extensions = new StringBuilder();

        if (index < parts.length && isAlpha(parts[index])
                && parts[index].length() >= 2 && parts[index].length() <= 8) {
            language = parts[index].toLowerCase(ROOT);
            index++;
            // extlang：最多 3 个 3 字母子标签，AOSP 不并入 Locale。
            int extlang = 0;
            while (index < parts.length && extlang < 3 && parts[index].length() == 3
                    && isAlpha(parts[index])) {
                index++;
                extlang++;
            }
        } else {
            return ROOT;
        }

        if (index < parts.length && parts[index].length() == 4 && isAlpha(parts[index])) {
            script = titleCase(parts[index]);
            index++;
        }
        if (index < parts.length
                && ((parts[index].length() == 2 && isAlpha(parts[index]))
                    || (parts[index].length() == 3 && isDigit(parts[index])))) {
            country = parts[index].toUpperCase(ROOT);
            index++;
        }
        while (index < parts.length && isVariantSubtag(parts[index])) {
            if (variants.length() > 0) variants.append('_');
            variants.append(parts[index]);
            index++;
        }
        while (index < parts.length) {
            String singleton = parts[index];
            if (singleton.length() != 1 || !isAlnum(singleton)) return ROOT;
            char key = Character.toLowerCase(singleton.charAt(0));
            StringBuilder extension = new StringBuilder().append(key);
            index++;
            while (index < parts.length && parts[index].length() >= 2
                    && parts[index].length() <= 8 && isAlnum(parts[index])) {
                extension.append('-').append(parts[index].toLowerCase(ROOT));
                index++;
            }
            if (extension.length() == 1) return ROOT;
            if (extensions.length() > 0) extensions.append('-');
            extensions.append(extension);
            if (key == 'x' && index < parts.length) return ROOT;
        }
        if (language.equals("und")) language = "";
        return new Locale(language, script, country, variants.toString(),
                extensions.toString());
    }

    private static boolean isAlpha(String value) {
        if (value.isEmpty()) return false;
        for (int index = 0; index < value.length(); index++) {
            char character = value.charAt(index);
            boolean alpha = (character >= 'a' && character <= 'z')
                    || (character >= 'A' && character <= 'Z');
            if (!alpha) return false;
        }
        return true;
    }

    private static boolean isDigit(String value) {
        if (value.isEmpty()) return false;
        for (int index = 0; index < value.length(); index++) {
            char character = value.charAt(index);
            if (character < '0' || character > '9') return false;
        }
        return true;
    }

    private static boolean isAlnum(String value) {
        if (value.isEmpty()) return false;
        for (int index = 0; index < value.length(); index++) {
            char character = value.charAt(index);
            boolean alnum = (character >= 'a' && character <= 'z')
                    || (character >= 'A' && character <= 'Z')
                    || (character >= '0' && character <= '9');
            if (!alnum) return false;
        }
        return true;
    }

    private static boolean isVariantSubtag(String value) {
        if (!isAlnum(value)) return false;
        if (value.length() >= 5 && value.length() <= 8) return true;
        return value.length() == 4 && value.charAt(0) >= '0' && value.charAt(0) <= '9';
    }

    private static String titleCase(String value) {
        if (value.isEmpty()) return value;
        return Character.toUpperCase(value.charAt(0))
                + value.substring(1).toLowerCase(ROOT);
    }

    private static final String[][] ISO3_LANG = {
        {"en", "eng"}, {"zh", "zho"}, {"fr", "fra"}, {"de", "deu"}, {"es", "spa"},
        {"ja", "jpn"}, {"ko", "kor"}, {"ru", "rus"}, {"it", "ita"}, {"pt", "por"},
        {"ar", "ara"}, {"hi", "hin"}, {"th", "tha"}, {"vi", "vie"}, {"id", "ind"},
        {"ms", "msa"}, {"nl", "nld"}, {"sv", "swe"}, {"no", "nor"}, {"da", "dan"},
        {"fi", "fin"}, {"pl", "pol"}, {"tr", "tur"}, {"uk", "ukr"}, {"cs", "ces"},
        {"sk", "slk"}, {"hu", "hun"}, {"ro", "ron"}, {"el", "ell"}, {"he", "heb"},
        {"iw", "heb"}, {"in", "ind"}, {"ji", "yid"}, {"fa", "fas"}, {"ur", "urd"},
        {"bn", "ben"}, {"ta", "tam"}, {"te", "tel"}, {"mr", "mar"}, {"gu", "guj"},
        {"kn", "kan"}, {"ml", "mal"}, {"pa", "pan"}, {"my", "mya"}, {"km", "khm"},
        {"lo", "lao"}, {"sr", "srp"}, {"hr", "hrv"}, {"bg", "bul"}, {"lt", "lit"},
        {"lv", "lav"}, {"et", "est"}, {"sl", "slv"}, {"ca", "cat"}, {"eu", "eus"},
        {"gl", "glg"}, {"af", "afr"}, {"sw", "swa"}, {"am", "amh"}, {"zu", "zul"},
        {"und", "und"}
    };

    private static final String[][] ISO3_CTRY = {
        {"CN", "CHN"}, {"TW", "TWN"}, {"HK", "HKG"}, {"MO", "MAC"}, {"US", "USA"},
        {"GB", "GBR"}, {"JP", "JPN"}, {"KR", "KOR"}, {"DE", "DEU"}, {"FR", "FRA"},
        {"IT", "ITA"}, {"ES", "ESP"}, {"RU", "RUS"}, {"CA", "CAN"}, {"AU", "AUS"},
        {"IN", "IND"}, {"BR", "BRA"}, {"MX", "MEX"}, {"SG", "SGP"}, {"MY", "MYS"},
        {"TH", "THA"}, {"VN", "VNM"}, {"ID", "IDN"}, {"PH", "PHL"}, {"NL", "NLD"},
        {"SE", "SWE"}, {"NO", "NOR"}, {"DK", "DNK"}, {"FI", "FIN"}, {"PL", "POL"},
        {"TR", "TUR"}, {"UA", "UKR"}, {"CH", "CHE"}, {"AT", "AUT"}, {"BE", "BEL"},
        {"IE", "IRL"}, {"PT", "PRT"}, {"GR", "GRC"}, {"IL", "ISR"}, {"AE", "ARE"},
        {"SA", "SAU"}, {"ZA", "ZAF"}, {"NZ", "NZL"}, {"AR", "ARG"}, {"CL", "CHL"}
    };

    private static String lookup3(String[][] table, String code) {
        for (int i = 0; i < table.length; i++) {
            if (table[i][0].equals(code)) return table[i][1];
        }
        return null;
    }

    /** AOSP 同形：语言的 ISO 639-2/T 三字母代码。 */
    public String getISO3Language() {
        String v = lookup3(ISO3_LANG, language);
        if (v != null) return v;
        if (language.length() == 3) return language;
        return language;
    }

    /** AOSP 同形：国家/地区的 ISO 3166-1 三字母代码。 */
    public String getISO3Country() {
        String v = lookup3(ISO3_CTRY, country);
        if (v != null) return v;
        if (country.length() == 3) return country;
        return country;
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

    public String toLanguageTag() {
        StringBuilder buffer = new StringBuilder(language.isEmpty() ? "und" : language);
        if (!script.isEmpty()) buffer.append('-').append(script);
        if (!country.isEmpty()) buffer.append('-').append(country);
        if (!variant.isEmpty()) {
            String[] parts = variant.split("_", -1);
            for (int index = 0; index < parts.length; index++) {
                if (!parts[index].isEmpty()) buffer.append('-').append(parts[index]);
            }
        }
        if (!extensions.isEmpty()) buffer.append('-').append(extensions);
        return buffer.toString();
    }

    public String getDisplayName() {
        return toString();
    }

    public String getDisplayLanguage() {
        return language;
    }

    public String getDisplayCountry() {
        return country;
    }

    @Override
    public String toString() {
        boolean hasVariant = !variant.isEmpty();
        StringBuilder result = new StringBuilder(language);
        if (!script.isEmpty()) result.append('_').append(script);
        if (!country.isEmpty()) result.append('_').append(country);
        if (hasVariant || !extensions.isEmpty()) {
            result.append('_');
            if (hasVariant) result.append(variant);
            if (!extensions.isEmpty()) {
                if (hasVariant) result.append('_');
                result.append(extensions);
            }
        }
        return result.length() == 0 ? "" : result.toString();
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof Locale)) return false;
        Locale locale = (Locale) other;
        return language.equals(locale.language) &&
            script.equals(locale.script) &&
            country.equals(locale.country) &&
            variant.equals(locale.variant) &&
            extensions.equals(locale.extensions);
    }

    @Override
    public int hashCode() {
        return javaHash(language) ^ javaHash(script) ^ javaHash(country)
                ^ javaHash(variant) ^ javaHash(extensions);
    }

    private static int javaHash(String value) {
        int result = 0;
        for (int index = 0; index < value.length(); index++) {
            result = 31 * result + value.charAt(index);
        }
        return result;
    }

    private static String normalizeLanguage(String value) {
        return normalize(value, false);
    }

    private static String normalizeCountry(String value) {
        return normalize(value, true);
    }

    private static String normalizeScript(String value) {
        if (value == null) return "";
        String trimmed = value.trim();
        if (trimmed.length() == 4 && isAlpha(trimmed)) return titleCase(trimmed);
        return trimmed;
    }

    private static String normalize(String value, boolean upper) {
        if (value == null) return "";
        StringBuilder output = new StringBuilder(value.length());
        for (int index = 0; index < value.length(); index++) {
            char character = value.charAt(index);
            if (upper && character >= 'a' && character <= 'z') {
                character = (char) (character - ('a' - 'A'));
            } else if (!upper && character >= 'A' && character <= 'Z') {
                character = (char) (character + ('a' - 'A'));
            }
            output.append(character);
        }
        return output.toString();
    }

    // ---- overlay：Category/getInstance/getScript/getBaseLocale/stripExtensions
    // API 补全（供 ResourceBundle/DateFormatSymbols/Scanner 等全量源编译）----
    public enum Category {
        DISPLAY(""),
        FORMAT("");

        private final String key;

        Category(String key) {
            this.key = key;
        }
    }

    public String getScript() {
        return script;
    }

    public boolean hasExtensions() {
        return !extensions.isEmpty();
    }

    /** AOSP 同形：返回指定 singleton 扩展（不含 key 本身），没有则返回 null。 */
    public String getExtension(char key) {
        if (extensions.isEmpty()) return null;
        String wanted = String.valueOf(Character.toLowerCase(key));
        String[] parts = extensions.split("-", -1);
        for (int index = 0; index < parts.length; index++) {
            if (!parts[index].equals(wanted)) continue;
            StringBuilder value = new StringBuilder();
            for (int next = index + 1; next < parts.length && parts[next].length() > 1; next++) {
                if (value.length() > 0) value.append('-');
                value.append(parts[next]);
            }
            return value.length() == 0 ? null : value.toString();
        }
        return null;
    }

    public java.util.Set<String> getExtensionKeys() {
        java.util.Set<String> keys = new java.util.LinkedHashSet<String>();
        if (extensions.isEmpty()) return keys;
        String[] parts = extensions.split("-", -1);
        for (int index = 0; index < parts.length; index++) {
            if (parts[index].length() == 1) keys.add(parts[index]);
        }
        return keys;
    }

    /** AOSP 同形：u 扩展里 key（2 字母）对应的 type；没有该 key 返回 null。 */
    public String getUnicodeLocaleType(String key) {
        if (key == null || key.length() != 2 || extensions.isEmpty()) return null;
        String wanted = key.toLowerCase(ROOT);
        String[] parts = extensions.split("-", -1);
        for (int index = 0; index < parts.length; index++) {
            if (!parts[index].equals("u")) continue;
            for (int scan = index + 1; scan < parts.length; scan++) {
                if (parts[scan].length() == 1) return null;
                if (parts[scan].length() != 2 || !parts[scan].equals(wanted)) continue;
                StringBuilder type = new StringBuilder();
                for (int next = scan + 1; next < parts.length; next++) {
                    if (parts[next].length() < 3 || parts[next].length() > 8) break;
                    if (type.length() > 0) type.append('-');
                    type.append(parts[next]);
                }
                return type.length() == 0 ? "" : type.toString();
            }
            return null;
        }
        return null;
    }

    public Locale stripExtensions() {
        return extensions.isEmpty() ? this
                : new Locale(language, script, country, variant, "");
    }

    public sun.util.locale.BaseLocale getBaseLocale() {
        return sun.util.locale.BaseLocale.getInstance(language, script, country, variant);
    }

    public static Locale getInstance(String language, String country, String variant) {
        return new Locale(language, country, variant);
    }

    public static Locale getInstance(String language, String script, String country,
                                     String variant, java.util.Set<String> extensions) {
        StringBuilder joined = new StringBuilder();
        if (extensions != null) {
            for (String extension : extensions) {
                if (extension == null || extension.isEmpty()) continue;
                if (joined.length() > 0) joined.append('-');
                joined.append(extension);
            }
        }
        return new Locale(language, script, country, variant, joined.toString());
    }

}
