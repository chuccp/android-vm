package android.icu.util;

import java.util.ArrayList;
import java.util.Collections;
import java.util.Iterator;
import java.util.LinkedHashMap;
import java.util.LinkedHashSet;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/**
 * android.icu.util.ULocale compatibility facade backed by java.util.Locale.
 * Carries BCP-47 language tag, script and Unicode locale keywords so Hermes Intl
 * (LocaleMatcher / LocaleObjectICU) can resolve locales on the guest runtime.
 */
public final class ULocale implements java.io.Serializable {
    public static final ULocale ROOT = new ULocale("");
    public static final ULocale ENGLISH = new ULocale("en");
    public static final ULocale US = new ULocale("en_US");
    public static final ULocale UK = new ULocale("en_GB");
    public static final ULocale FRENCH = new ULocale("fr");
    public static final ULocale GERMAN = new ULocale("de");
    public static final ULocale JAPAN = new ULocale("ja");
    public static final ULocale CHINA = new ULocale("zh_CN");
    public static final ULocale TAIWAN = new ULocale("zh_TW");

    public enum Category { DISPLAY, FORMAT, PRIVATE_USE }

    private final String language;
    private final String script;
    private final String country;
    private final String variant;
    private final Map<String, String> keywords;

    public ULocale(String localeID) {
        String id = localeID == null ? "" : localeID;
        String kwPart = "";
        int at = id.indexOf('@');
        if (at >= 0) {
            kwPart = id.substring(at + 1);
            id = id.substring(0, at);
        }
        // Accept BCP-47 tags too.
        id = id.replace('-', '_');
        String[] parts = id.split("_", -1);
        String lang = parts.length > 0 ? parts[0] : "";
        String sc = "";
        String reg = "";
        String var = "";
        for (int i = 1; i < parts.length; i++) {
            String p = parts[i];
            if (p.isEmpty()) continue;
            if (sc.isEmpty() && p.length() == 4 && isAlpha(p)) {
                sc = Character.toUpperCase(p.charAt(0)) + p.substring(1).toLowerCase(Locale.ROOT);
            } else if (reg.isEmpty() && ((p.length() == 2 && isAlpha(p)) || (p.length() == 3 && isDigit(p)))) {
                reg = p.toUpperCase(Locale.ROOT);
            } else if (var.isEmpty()) {
                var = p;
            }
        }
        if (lang.equalsIgnoreCase("und")) lang = "";
        this.language = lang.toLowerCase(Locale.ROOT);
        this.script = sc;
        this.country = reg;
        this.variant = var;
        Map<String, String> kws = new LinkedHashMap<>();
        if (!kwPart.isEmpty()) {
            for (String kv : kwPart.split(";")) {
                int eq = kv.indexOf('=');
                if (eq > 0) kws.put(kv.substring(0, eq), kv.substring(eq + 1));
            }
        }
        this.keywords = kws;
    }

    private ULocale(String language, String script, String country, String variant, Map<String, String> kws) {
        this.language = language == null ? "" : language.toLowerCase(Locale.ROOT);
        this.script = script == null ? "" : script;
        this.country = country == null ? "" : country.toUpperCase(Locale.ROOT);
        this.variant = variant == null ? "" : variant;
        this.keywords = kws == null ? new LinkedHashMap<>() : new LinkedHashMap<>(kws);
    }

    public ULocale(String language, String country) { this(language, "", country, "", null); }
    public ULocale(String language, String country, String variant) { this(language, "", country, variant, null); }
    public ULocale(String language, String script, String country, String variant) { this(language, script, country, variant, null); }

    private static boolean isAlpha(String s) {
        for (int i = 0; i < s.length(); i++) if (!Character.isLetter(s.charAt(i))) return false;
        return true;
    }
    private static boolean isDigit(String s) {
        for (int i = 0; i < s.length(); i++) if (!Character.isDigit(s.charAt(i))) return false;
        return true;
    }

    public static ULocale getDefault() { return forLocale(Locale.getDefault()); }
    public static ULocale getDefault(Category category) { return forLocale(Locale.getDefault()); }

    public static ULocale forLocale(Locale locale) {
        if (locale == null) return getDefault();
        return forLanguageTag(locale.toLanguageTag());
    }

    public static ULocale forLanguageTag(String languageTag) {
        if (languageTag == null || languageTag.isEmpty()) return new ULocale("", "", "", "", null);
        String[] segments = languageTag.split("-");
        String lang = segments.length > 0 ? segments[0] : "";
        if (lang.equalsIgnoreCase("und")) lang = "";
        String script = "";
        String region = "";
        String variant = "";
        Map<String, String> kws = new LinkedHashMap<>();
        int i = 1;
        while (i < segments.length) {
            String s = segments[i];
            if (s.isEmpty()) { i++; continue; }
            if (s.length() == 1) break; // extension/private use
            if (script.isEmpty() && s.length() == 4 && isAlpha(s)) {
                script = Character.toUpperCase(s.charAt(0)) + s.substring(1).toLowerCase(Locale.ROOT);
            } else if (region.isEmpty() && ((s.length() == 2 && isAlpha(s)) || (s.length() == 3 && isDigit(s)))) {
                region = s.toUpperCase(Locale.ROOT);
            } else if (variant.isEmpty()) {
                variant = s;
            }
            i++;
        }
        // Unicode locale extension: -u-k-v-...
        for (int j = 1; j < segments.length; j++) {
            if (segments[j].equals("u")) {
                int p = j + 1;
                while (p < segments.length) {
                    String key = segments[p];
                    if (key.length() != 2) { p++; continue; }
                    p++;
                    List<String> vals = new ArrayList<>();
                    while (p < segments.length && segments[p].length() >= 3 && segments[p].length() <= 8) {
                        vals.add(segments[p]); p++;
                    }
                    String val = vals.isEmpty() ? "" : String.join("-", vals);
                    kws.put(key, val);
                }
                break;
            }
        }
        return new ULocale(lang, script, region, variant, kws);
    }

    public static String canonicalize(String localeID) { return new ULocale(localeID).toLanguageTag(); }
    public static String createCanonical(String localeID) { return canonicalize(localeID); }
    public static ULocale createCanonical(ULocale locale) { return locale == null ? ROOT : locale; }

    public String getLanguage() { return language; }
    public String getScript() { return script; }
    public String getCountry() { return country; }
    public String getVariant() { return variant; }
    public String getBaseName() { return language + (country.isEmpty() ? "" : "_" + country); }
    public String getName() { return getBaseName() + (variant.isEmpty() ? "" : "_" + variant); }
    public String getDisplayName() { return toLocale().getDisplayName(); }
    public String getDisplayName(ULocale displayLocale) { return toLocale().getDisplayName(toLocale(displayLocale)); }
    public String getDisplayLanguage() { return toLocale().getDisplayLanguage(); }
    public String getDisplayCountry() { return toLocale().getDisplayCountry(); }

    public Iterator<String> getKeywords() { return keywords.keySet().iterator(); }
    public String getKeywordValue(String keywordName) { return keywords.get(keywordName); }
    public ULocale setKeywordValue(String keyword, String value) {
        Map<String, String> kws = new LinkedHashMap<>(keywords);
        if (value == null) kws.remove(keyword); else kws.put(keyword, value);
        return new ULocale(language, script, country, variant, kws);
    }
    public Map<String, String> getUnicodeLocaleAttributes() { return Collections.emptyMap(); }

    public Locale toLocale() {
        if (country.isEmpty() && variant.isEmpty()) return new Locale(language);
        if (variant.isEmpty()) return new Locale(language, country);
        return new Locale(language, country, variant);
    }

    private static Locale toLocale(ULocale u) { return u == null ? Locale.getDefault() : u.toLocale(); }

    public String toLanguageTag() {
        StringBuilder sb = new StringBuilder();
        sb.append(language.isEmpty() ? "und" : language);
        if (!script.isEmpty()) sb.append('-').append(script);
        if (!country.isEmpty()) sb.append('-').append(country);
        if (!variant.isEmpty()) sb.append('-').append(variant);
        if (!keywords.isEmpty()) {
            sb.append("-u");
            for (Map.Entry<String, String> e : keywords.entrySet()) {
                sb.append('-').append(e.getKey());
                if (e.getValue() != null && !e.getValue().isEmpty()) sb.append('-').append(e.getValue());
            }
        }
        return sb.toString();
    }

    public static ULocale addLikelySubtags(ULocale locale) {
        if (locale == null) return ROOT;
        if (!locale.script.isEmpty()) return locale;
        String s = likelyScript(locale.language, locale.country);
        return new ULocale(locale.language, s, locale.country, locale.variant, locale.keywords);
    }

    private static String likelyScript(String lang, String country) {
        if (lang.equals("zh")) {
            return (country.equals("TW") || country.equals("HK") || country.equals("MO")) ? "Hant" : "Hans";
        }
        if (lang.equals("sr") || lang.equals("bs") || lang.equals("uk") || lang.equals("ru") || lang.equals("be") || lang.equals("bg")) return "Cyrl";
        if (lang.equals("ja")) return "Jpan";
        if (lang.equals("ko")) return "Kore";
        if (lang.equals("ar") || lang.equals("fa") || lang.equals("ur")) return "Arab";
        if (lang.equals("he") || lang.equals("iw")) return "Hebr";
        if (lang.equals("th")) return "Thai";
        if (lang.equals("hi") || lang.equals("mr") || lang.equals("ne")) return "Deva";
        if (lang.equals("el")) return "Grek";
        if (lang.equals("am")) return "Ethi";
        if (lang.equals("ka")) return "Geor";
        if (lang.equals("kn")) return "Knda";
        return "Latn";
    }

    private static final String[] COMMON_LOCALES = {
        "en_US", "en_GB", "zh_CN", "zh_TW", "zh_HK", "ja_JP", "ko_KR", "fr_FR", "de_DE", "es_ES",
        "it_IT", "pt_BR", "ru_RU", "ar_EG", "hi_IN", "th_TH", "vi_VN", "id_ID", "tr_TR", "nl_NL",
        "pl_PL", "sv_SE", "uk_UA", "he_IL", "el_GR", "cs_CZ", "da_DK", "fi_FI", "nb_NO"
    };

    public static ULocale[] getAvailableLocales() {
        LinkedHashSet<ULocale> out = new LinkedHashSet<>();
        out.add(ROOT);
        for (String tag : COMMON_LOCALES) out.add(forLanguageTag(tag));
        return out.toArray(new ULocale[0]);
    }
    public static String[] getISOCountries() { return Locale.getISOCountries(); }
    public static String[] getISOLanguages() { return Locale.getISOLanguages(); }
    public static ULocale[] getAvailableLocales(int key) { return getAvailableLocales(); }

    /** Unicode locale likely-subtags acceptLanguage。 */
    public static ULocale acceptLanguage(ULocale[] acceptLanguage, ULocale[] availableLocales, boolean[] fallback) {
        ULocale requested = (acceptLanguage != null && acceptLanguage.length > 0) ? acceptLanguage[0] : getDefault();
        if (fallback != null && fallback.length > 0) fallback[0] = true;
        if (availableLocales != null) {
            for (ULocale avail : availableLocales) {
                if (avail != null && avail.language.equals(requested.language) && avail.country.equals(requested.country)) {
                    if (fallback != null && fallback.length > 0) fallback[0] = false;
                    return avail;
                }
            }
            for (ULocale avail : availableLocales) {
                if (avail != null && avail.language.equals(requested.language)) {
                    if (fallback != null && fallback.length > 0) fallback[0] = false;
                    return avail;
                }
            }
        }
        return requested;
    }
    public static ULocale acceptLanguage(String[] acceptLanguage, ULocale[] availableLocales, boolean[] fallback) {
        ULocale[] arr = acceptLanguage == null ? null : new ULocale[acceptLanguage.length];
        if (arr != null) for (int i = 0; i < arr.length; i++) arr[i] = forLanguageTag(acceptLanguage[i]);
        return acceptLanguage(arr, availableLocales, fallback);
    }
    public static ULocale acceptLanguage(ULocale[] acceptLanguage, boolean[] fallback) {
        return (acceptLanguage != null && acceptLanguage.length > 0) ? acceptLanguage[0] : getDefault();
    }

    @Override public boolean equals(Object o) {
        if (!(o instanceof ULocale)) return false;
        ULocale u = (ULocale) o;
        return language.equals(u.language) && script.equals(u.script) && country.equals(u.country)
                && variant.equals(u.variant) && keywords.equals(u.keywords);
    }
    @Override public int hashCode() {
        return language.hashCode() * 31 + country.hashCode() * 17 + script.hashCode() * 7 + variant.hashCode() + keywords.hashCode();
    }
    @Override public String toString() {
        return toLanguageTag();
    }

    public static final class Builder {
        private String language = "";
        private String script = "";
        private String region = "";
        private String variant = "";
        private final Map<String, String> keywords = new LinkedHashMap<>();

        public Builder() {}
        public Builder setLocale(ULocale locale) {
            if (locale != null) {
                language = locale.language; script = locale.script; region = locale.country;
                variant = locale.variant; keywords.clear(); keywords.putAll(locale.keywords);
            }
            return this;
        }
        public Builder setLanguageTag(String languageTag) {
            ULocale u = ULocale.forLanguageTag(languageTag);
            return setLocale(u);
        }
        public Builder setLanguage(String language) { this.language = language == null ? "" : language.toLowerCase(Locale.ROOT); return this; }
        public Builder setScript(String script) { this.script = script == null ? "" : script; return this; }
        public Builder setRegion(String region) { this.region = region == null ? "" : region.toUpperCase(Locale.ROOT); return this; }
        public Builder setVariant(String variant) { this.variant = variant == null ? "" : variant; return this; }
        public Builder clearExtensions() { keywords.clear(); return this; }
        public Builder setUnicodeLocaleKeyword(String key, String type) {
            if (key != null) {
                if (type == null) keywords.remove(key); else keywords.put(key, type);
            }
            return this;
        }
        public ULocale build() {
            return new ULocale(language, script, region, variant, keywords);
        }
    }
}
