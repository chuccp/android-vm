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
    private final String country;
    private final String variant;

    public Locale(String language, String country, String variant) {
        this.language = normalizeLanguage(language);
        this.country = normalizeCountry(country);
        this.variant = variant == null ? "" : variant;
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
            Locale cached = cachedHostLocale;
            if (cached != null && cached.language.equals(language)
                    && cached.country.equals(country)) {
                return cached;
            }
            cached = new Locale(language, country);
            cachedHostLocale = cached;
            return cached;
        } catch (Throwable ignored) {
            return null;
        }
    }

    public static void setDefault(Locale locale) {
        if (locale == null) throw new NullPointerException("locale");
        defaultLocale = locale;
        defaultOverridden = true;
    }

    public static Locale forLanguageTag(String tag) {
        if (tag == null) throw new NullPointerException("languageTag");
        String normalized = tag.replace('_', '-');
        String[] parts = normalized.split("-", -1);
        String language = parts.length > 0 ? parts[0] : "";
        String country = "";
        String variant = "";
        if (parts.length > 1) {
            if (parts[1].length() == 2 ||
                    parts[1].length() == 3) {
                country = parts[1];
            } else {
                variant = parts[1];
            }
        }
        if (parts.length > 2) {
            StringBuilder remaining = new StringBuilder();
            for (int index = 2; index < parts.length; index++) {
                if (remaining.length() > 0) remaining.append('_');
                remaining.append(parts[index]);
            }
            variant = remaining.toString();
        }
        return new Locale(language, country, variant);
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
        if (language.isEmpty()) return "und";
        return country.isEmpty() ? language : language + "-" + country;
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
        StringBuilder result = new StringBuilder(language);
        if (!country.isEmpty()) result.append('_').append(country);
        if (!variant.isEmpty()) result.append('_').append(variant);
        return result.length() == 0 ? "" : result.toString();
    }

    @Override
    public boolean equals(Object other) {
        if (this == other) return true;
        if (!(other instanceof Locale)) return false;
        Locale locale = (Locale) other;
        return language.equals(locale.language) &&
            country.equals(locale.country) &&
            variant.equals(locale.variant);
    }

    @Override
    public int hashCode() {
        return javaHash(language) ^ javaHash(country) ^ javaHash(variant);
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
        return "";
    }

    public String getUnicodeLocaleType(String key) {
        return null;
    }

    public Locale stripExtensions() {
        return this;
    }

    public sun.util.locale.BaseLocale getBaseLocale() {
        return sun.util.locale.BaseLocale.getInstance(language, "", country, variant);
    }

    public static Locale getInstance(String language, String country, String variant) {
        return new Locale(language, country, variant);
    }

    public static Locale getInstance(String language, String script, String country,
                                     String variant, java.util.Set<String> extensions) {
        return new Locale(language, country, variant);
    }

}
