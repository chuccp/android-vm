package java.util.regex;

import java.util.ArrayList;
import java.util.Collections;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

public final class Pattern {
    public static final int UNIX_LINES = 0x01;
    public static final int CASE_INSENSITIVE = 0x02;
    public static final int COMMENTS = 0x04;
    public static final int MULTILINE = 0x08;
    public static final int LITERAL = 0x10;
    public static final int DOTALL = 0x20;
    public static final int UNICODE_CASE = 0x40;
    public static final int CANON_EQ = 0x80;
    public static final int UNICODE_CHARACTER_CLASS = 0x100;

    // RE2J 编译产物按需构建：绝大多数 matches()/lookingAt()/find()/replace
    // 已走宿主正则桥，不必在 Pattern.compile 时立即付出 RE2J Parser/Compiler
    // 的解释执行成本。
    private volatile com.google.re2j.Pattern implementation;
    private final String original;
    private final int vmFlags;
    // 编译期缓存：Pattern 本身不可变，重复 compile 同一表达式时直接复用。
    // 解释执行下 RE2J 编译器（Parser/Compiler）成本极高，而大量通用库/网络栈会
    // 在每次请求/序列化时重复 compile 常量正则。限制容量避免无限增长。
    private static final HashMap<String, Pattern> COMPILE_CACHE = new HashMap<>();
    private static final int COMPILE_CACHE_LIMIT = 384;

    private Pattern(String expression, int flags) {
        this.original = expression;
        this.vmFlags = flags;
    }

    private static com.google.re2j.Pattern buildImplementation(String expression, int flags) {
        int translatedFlags = flags & (
            com.google.re2j.Pattern.CASE_INSENSITIVE |
                com.google.re2j.Pattern.MULTILINE |
                com.google.re2j.Pattern.DOTALL);
        String source = translateJavaUnicodeEscapes(translateNamedGroups(expression));
        if ((flags & LITERAL) != 0) {
            source = quote(source);
        }
        try {
            return com.google.re2j.Pattern.compile(source, translatedFlags);
        } catch (com.google.re2j.PatternSyntaxException first) {
            // re2j 不支持 Java 的占有量词（?+/++/*+/{m,n}+）与部分 POSIX
            // 字符类（\p{Digit}/\p{XDigit} 等，Kotlin toFloatOrNull 的 float
            // regex 即此类）。按语义翻译后重试；仍失败则抛原异常。
            String translated = translateJavaPossessiveQuantifiers(source);
            translated = translateJavaCharacterClasses(translated);
            if (translated.equals(source)) {
                throw new PatternSyntaxException(
                    first.getDescription(), first.getPattern(), first.getIndex());
            }
            try {
                return com.google.re2j.Pattern.compile(translated, translatedFlags);
            } catch (com.google.re2j.PatternSyntaxException second) {
                throw new PatternSyntaxException(
                    second.getDescription(), second.getPattern(), second.getIndex());
            }
        }
    }

    public static Pattern compile(String expression) {
        return compile(expression, 0);
    }

    public static Pattern compile(String expression, int flags) {
        if (expression == null) {
            throw new NullPointerException("regex");
        }
        String key = flags + "\u0000" + expression;
        synchronized (COMPILE_CACHE) {
            Pattern cached = COMPILE_CACHE.get(key);
            if (cached != null) return cached;
        }
        Pattern created = new Pattern(expression, flags);
        synchronized (COMPILE_CACHE) {
            if (COMPILE_CACHE.size() >= COMPILE_CACHE_LIMIT) COMPILE_CACHE.clear();
            Pattern prev = COMPILE_CACHE.put(key, created);
            if (prev != null) return prev;
        }
        return created;
    }

    public static boolean matches(String expression, CharSequence input) {
        return compile(expression).matcher(input).matches();
    }

    public static String quote(String value) {
        return com.google.re2j.Pattern.quote(value);
    }

    public String pattern() {
        return original;
    }

    int vmFlags() {
        return vmFlags;
    }

    public int flags() {
        return vmFlags;
    }

    public Matcher matcher(CharSequence input) {
        return new Matcher(this, input);
    }

    public String[] split(CharSequence input) {
        return split(input, 0);
    }

    public String[] split(CharSequence input, int limit) {
        String[] values = implementation().split(
            input.toString(),
            limit
        );
        if (limit == 0) return values;
        List<String> result = new ArrayList<>(values.length);
        Collections.addAll(result, values);
        while (result.size() < limit) {
            result.add("");
        }
        return result.toArray(new String[0]);
    }

    @Override
    public String toString() {
        return original;
    }

    com.google.re2j.Pattern implementation() {
        com.google.re2j.Pattern impl = implementation;
        if (impl != null) return impl;
        synchronized (this) {
            impl = implementation;
            if (impl == null) {
                impl = buildImplementation(original, vmFlags);
                implementation = impl;
            }
            return impl;
        }
    }

    Map<String, Integer> namedGroups() {
        return implementation().namedGroups();
    }

    /**
     * Java 正则的 \\uXXXX 字符转义 -> re2j 的 \\x{XXXX}。re2j 不认 \\u 转义
     * （如 [\\u4E00-\\u9FA5]），而 Java 字符串来源（资源/配置里的字面量
     * 正则）可能直接携带反斜杠形式。转义对按两字符扫描，保证 \\\\uXXXX
     * 这类字面反斜杠序列不被误改。
     */
    private static String translateJavaUnicodeEscapes(String expression) {
        if (expression.indexOf("\\u") < 0) return expression;
        StringBuilder out = new StringBuilder(expression.length() + 8);
        int i = 0;
        int len = expression.length();
        while (i < len) {
            char c = expression.charAt(i);
            if (c == '\\' && i + 5 < len && expression.charAt(i + 1) == 'u') {
                int value = 0;
                boolean valid = true;
                for (int k = i + 2; k < i + 6; k++) {
                    int digit = Character.digit(expression.charAt(k), 16);
                    if (digit < 0) {
                        valid = false;
                        break;
                    }
                    value = (value << 4) | digit;
                }
                if (valid) {
                    out.append("\\x{").append(Integer.toHexString(value)).append('}');
                    i += 6;
                    continue;
                }
            }
            if (c == '\\' && i + 1 < len) {
                out.append(c).append(expression.charAt(i + 1));
                i += 2;
                continue;
            }
            out.append(c);
            i++;
        }
        return out.toString();
    }

    /**
     * Java 占有量词 -> re2j 可编译形态：去掉紧跟量词后的 '+'（?+、*+、++、
     * {m,n}+）。RE2 无回溯，贪婪/占有在匹配语言上通常一致（常见于
     * GMS regex 如 {@code \|ID\|([^|]+)\|:?+(.*)}）。
     */
    private static String translateJavaPossessiveQuantifiers(String expression) {
        StringBuilder out = new StringBuilder(expression.length());
        boolean inClass = false;
        boolean lastQuantifier = false;
        int i = 0;
        int len = expression.length();
        while (i < len) {
            char c = expression.charAt(i);
            if (c == '\\' && i + 1 < len) {
                out.append(c).append(expression.charAt(i + 1));
                i += 2;
                lastQuantifier = false;
                continue;
            }
            if (inClass) {
                out.append(c);
                if (c == ']') inClass = false;
                i++;
                continue;
            }
            if (c == '[') {
                inClass = true;
                out.append(c);
                i++;
                lastQuantifier = false;
                continue;
            }
            if (c == '+' && lastQuantifier) {
                // 占有量词修饰符：丢弃
                i++;
                lastQuantifier = false;
                continue;
            }
            if (c == '?') {
                // '(?' 是分组构造前缀而非量词
                boolean groupPrefix = out.length() > 0
                        && out.charAt(out.length() - 1) == '(';
                out.append(c);
                i++;
                lastQuantifier = !groupPrefix;
                continue;
            }
            if (c == '*' || c == '+') {
                out.append(c);
                i++;
                lastQuantifier = true;
                continue;
            }
            if (c == '{') {
                int close = expression.indexOf('}', i + 1);
                if (close > i + 1) {
                    boolean quant = true;
                    boolean sawDigit = false;
                    for (int k = i + 1; k < close; k++) {
                        char d = expression.charAt(k);
                        if (d >= '0' && d <= '9') {
                            sawDigit = true;
                        } else if (d != ',') {
                            quant = false;
                            break;
                        }
                    }
                    if (quant && sawDigit) {
                        out.append(expression, i, close + 1);
                        i = close + 1;
                        lastQuantifier = true;
                        continue;
                    }
                }
            }
            out.append(c);
            i++;
            lastQuantifier = false;
        }
        return out.toString();
    }

    /**
     * Java/POSIX 预定义字符类 -> re2j 可编译形态。
     *
     * <p>Java 的 \p{Digit}/\p{XDigit}/\p{Alpha} 等是 java.util.regex 的
     * 命名类，re2j 只认 Unicode 类别（\p{Nd}/\p{L}…）。仅在被 re2j 拒绝
     * 后调用；字符类内的 XDigit/Blank/ASCII 需要以区间形式展开（避免嵌套
     * 方括号），类外则用 [...] 包装。
     */
    private static String translateJavaCharacterClasses(String expression) {
        StringBuilder out = new StringBuilder(expression.length() + 16);
        int classDepth = 0;
        for (int i = 0; i < expression.length();) {
            char c = expression.charAt(i);
            if (c == '\\' && i + 2 < expression.length()
                    && (expression.charAt(i + 1) == 'p' || expression.charAt(i + 1) == 'P')
                    && expression.charAt(i + 2) == '{') {
                int end = expression.indexOf('}', i + 3);
                if (end > 0) {
                    String name = expression.substring(i + 3, end);
                    String mapped = mapJavaCharacterClass(
                        name, expression.charAt(i + 1) == 'P', classDepth > 0);
                    if (mapped != null) {
                        out.append(mapped);
                        i = end + 1;
                        continue;
                    }
                }
            }
            if (c == '\\' && i + 1 < expression.length()) {
                out.append(c).append(expression.charAt(i + 1));
                i += 2;
                continue;
            }
            if (c == '[') {
                classDepth++;
            } else if (c == ']' && classDepth > 0) {
                classDepth--;
            }
            out.append(c);
            i++;
        }
        return out.toString();
    }

    private static String mapJavaCharacterClass(String name, boolean negated,
                                                boolean insideClass) {
        switch (name) {
            case "Digit":
            case "IsDigit":
            case "javaDigit":
                return negated ? "\\P{Nd}" : "\\p{Nd}";
            case "Alphabetic":
            case "IsAlphabetic":
            case "Alpha":
            case "IsAlpha":
            case "IsLetter":
            case "javaAlphabetic":
            case "javaLetter":
                return negated ? "\\P{L}" : "\\p{L}";
            case "Lower":
            case "IsLower":
            case "javaLowerCase":
                return negated ? "\\P{Ll}" : "\\p{Ll}";
            case "Upper":
            case "IsUpper":
            case "javaUpperCase":
                return negated ? "\\P{Lu}" : "\\p{Lu}";
            case "Space":
            case "IsSpace":
            case "javaWhitespace":
                return negated ? "\\S" : "\\s";
            case "Punct":
            case "IsPunct":
                return negated ? "\\P{P}" : "\\p{P}";
            case "Cntrl":
            case "IsCntrl":
                return negated ? "\\P{Cc}" : "\\p{Cc}";
            case "Alnum":
            case "IsAlnum":
            case "javaLetterOrDigit":
                if (negated) {
                    return insideClass ? null : "[^\\p{L}\\p{Nd}]";
                }
                return insideClass ? "\\p{L}\\p{Nd}" : "[\\p{L}\\p{Nd}]";
            case "XDigit":
            case "IsXDigit":
                if (negated) {
                    return insideClass ? null : "[^0-9A-Fa-f]";
                }
                return insideClass ? "0-9A-Fa-f" : "[0-9A-Fa-f]";
            case "Blank":
            case "IsBlank":
                if (negated) {
                    return insideClass ? null : "[^ \\t]";
                }
                return insideClass ? " \\t" : "[ \\t]";
            case "ASCII":
            case "IsASCII":
                if (negated) {
                    return insideClass ? null : "[^\\x00-\\x7F]";
                }
                return insideClass ? "\\x00-\\x7F" : "[\\x00-\\x7F]";
            default:
                return null;
        }
    }

    private static String translateNamedGroups(String expression) {
        // 绝大多数正则不含命名分组；直接返回原串，避免逐字符重建。
        if (expression.indexOf("(?<") < 0) return expression;
        StringBuilder output = new StringBuilder(expression.length() + 8);
        int index = 0;
        while (index < expression.length()) {
            if (index + 3 < expression.length() &&
                    expression.charAt(index) == '(' &&
                    expression.charAt(index + 1) == '?' &&
                    expression.charAt(index + 2) == '<') {
                char next = expression.charAt(index + 3);
                if (next != '=' && next != '!') {
                    output.append("(?P<");
                    index += 3;
                    continue;
                }
            }
            output.append(expression.charAt(index++));
        }
        return output.toString();
    }
}
