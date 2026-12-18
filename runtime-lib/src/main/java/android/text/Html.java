package android.text;

import android.graphics.drawable.Drawable;
import org.xml.sax.XMLReader;

/**
 * Guest 侧 android.text.Html（lib owner）。
 *
 * <p>提供 AOSP 公共接口面（含 TagHandler / ImageGetter），并用轻量解析
 * 把常见 HTML 片段降为纯文本 Spanned 结果，保证依赖 Html 的模板与
 * 富文本组件可以链接和执行。
 */
public class Html {
    public static final int FROM_HTML_MODE_LEGACY = 0;
    public static final int FROM_HTML_MODE_COMPACT = 63;
    public static final int FROM_HTML_MODE_FLAG_SEPARATE_BLOCKS = 1;
    public static final int FROM_HTML_MODE_FLAG_DIV_IS_BLOCK = 2;
    public static final int TO_HTML_PARAGRAPH_LINES_CONSECUTIVE = 0;
    public static final int TO_HTML_PARAGRAPH_LINES_INDIVIDUAL = 1;

    public interface ImageGetter {
        Drawable getDrawable(String source);
    }

    public interface TagHandler {
        void handleTag(boolean opening, String tag, Editable output, XMLReader xmlReader);
    }

    public static Spanned fromHtml(String source) {
        return fromHtml(source, FROM_HTML_MODE_LEGACY, null, null);
    }

    public static Spanned fromHtml(String source, int flags) {
        return fromHtml(source, flags, null, null);
    }

    public static Spanned fromHtml(String source, ImageGetter imageGetter,
                                   TagHandler tagHandler) {
        return fromHtml(source, FROM_HTML_MODE_LEGACY, imageGetter, tagHandler);
    }

    public static Spanned fromHtml(String source, int flags, ImageGetter imageGetter,
                                   TagHandler tagHandler) {
        if (source == null) return new SpannableStringBuilder("");
        StringBuilder out = new StringBuilder(source.length());
        int i = 0;
        int len = source.length();
        while (i < len) {
            char c = source.charAt(i);
            if (c == '<') {
                int end = source.indexOf('>', i + 1);
                if (end > i) {
                    String raw = source.substring(i + 1, end).trim();
                    if (raw.startsWith("br") || raw.startsWith("BR") ||
                        raw.startsWith("p") || raw.startsWith("/p") ||
                        raw.startsWith("div") || raw.startsWith("/div")) {
                        if (out.length() > 0 && out.charAt(out.length() - 1) != '\n') {
                            out.append('\n');
                        }
                    }
                    if (tagHandler != null && raw.length() > 0) {
                        boolean closing = raw.startsWith("/");
                        String name = closing ? raw.substring(1).trim() : raw;
                        int sp = name.indexOf(' ');
                        if (sp > 0) name = name.substring(0, sp);
                        if (name.endsWith("/")) name = name.substring(0, name.length() - 1);
                        try {
                            SpannableStringBuilder buf = new SpannableStringBuilder(out);
                            tagHandler.handleTag(!closing, name.toLowerCase(), buf, null);
                            out.setLength(0);
                            out.append(buf.toString());
                        } catch (Throwable ignored) {
                        }
                    }
                    i = end + 1;
                    continue;
                }
            } else if (c == '&') {
                int semi = source.indexOf(';', i + 1);
                if (semi > i && semi - i <= 10) {
                    String ent = source.substring(i + 1, semi);
                    if ("nbsp".equals(ent)) { out.append(' '); i = semi + 1; continue; }
                    if ("amp".equals(ent)) { out.append('&'); i = semi + 1; continue; }
                    if ("lt".equals(ent)) { out.append('<'); i = semi + 1; continue; }
                    if ("gt".equals(ent)) { out.append('>'); i = semi + 1; continue; }
                    if ("quot".equals(ent)) { out.append('"'); i = semi + 1; continue; }
                    if ("#39".equals(ent) || "apos".equals(ent)) { out.append('\''); i = semi + 1; continue; }
                    if (ent.startsWith("#")) {
                        try {
                            int cp = ent.startsWith("#x") || ent.startsWith("#X")
                                    ? Integer.parseInt(ent.substring(2), 16)
                                    : Integer.parseInt(ent.substring(1));
                            out.appendCodePoint(cp);
                            i = semi + 1;
                            continue;
                        } catch (Throwable ignored) {
                        }
                    }
                }
            }
            out.append(c);
            i++;
        }
        return new SpannableStringBuilder(out);
    }

    public static String toHtml(Spanned text) {
        return text == null ? "" : text.toString();
    }
}
