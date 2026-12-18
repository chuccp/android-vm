package android.webkit;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * AOSP android.webkit.MimeTypeMap 的 guest 面：常见扩展名 ↔ MIME 类型映射，
 * 供图片管线（Fresco 等）与 WebView 调用。
 */
public class MimeTypeMap {
    private static final MimeTypeMap SINGLETON = new MimeTypeMap();
    private static final Map<String, String> EXT_TO_MIME = new HashMap<>();
    private static final Map<String, String> MIME_TO_EXT = new HashMap<>();

    static {
        put("apk", "application/vnd.android.package-archive");
        put("bin", "application/octet-stream");
        put("css", "text/css");
        put("csv", "text/csv");
        put("doc", "application/msword");
        put("docx", "application/vnd.openxmlformats-officedocument.wordprocessingml.document");
        put("gif", "image/gif");
        put("gz", "application/gzip");
        put("htm", "text/html");
        put("html", "text/html");
        put("ico", "image/x-icon");
        put("jpeg", "image/jpeg");
        put("jpg", "image/jpeg");
        put("js", "application/javascript");
        put("json", "application/json");
        put("m4a", "audio/mp4");
        put("m4v", "video/mp4");
        put("md", "text/markdown");
        put("mkv", "video/x-matroska");
        put("mp3", "audio/mpeg");
        put("mp4", "video/mp4");
        put("mpeg", "video/mpeg");
        put("mpg", "video/mpeg");
        put("ogg", "audio/ogg");
        put("pdf", "application/pdf");
        put("png", "image/png");
        put("ppt", "application/vnd.ms-powerpoint");
        put("pptx", "application/vnd.openxmlformats-officedocument.presentationml.presentation");
        put("svg", "image/svg+xml");
        put("tar", "application/x-tar");
        put("txt", "text/plain");
        put("wav", "audio/x-wav");
        put("webm", "video/webm");
        put("webp", "image/webp");
        put("xls", "application/vnd.ms-excel");
        put("xlsx", "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
        put("xml", "text/xml");
        put("zip", "application/zip");
        put("3gp", "video/3gpp");
        put("3gpp", "audio/3gpp");
        put("aac", "audio/aac");
        put("bmp", "image/x-ms-bmp");
        put("flv", "video/x-flv");
        put("heic", "image/heic");
        put("heif", "image/heif");
        put("mov", "video/quicktime");
        put("otf", "font/opentype");
        put("ttf", "font/ttf");
        put("woff", "font/woff");
        put("woff2", "font/woff2");
    }

    private static void put(String ext, String mime) {
        EXT_TO_MIME.put(ext, mime);
        if (!MIME_TO_EXT.containsKey(mime)) MIME_TO_EXT.put(mime, ext);
    }

    private MimeTypeMap() {}

    public static MimeTypeMap getSingleton() {
        return SINGLETON;
    }

    public String getMimeTypeFromExtension(String extension) {
        if (extension == null) return null;
        return EXT_TO_MIME.get(extension.toLowerCase(Locale.ROOT));
    }

    public String getExtensionFromMimeType(String mimeType) {
        if (mimeType == null) return null;
        int semi = mimeType.indexOf(';');
        if (semi >= 0) mimeType = mimeType.substring(0, semi);
        return MIME_TO_EXT.get(mimeType.trim().toLowerCase(Locale.ROOT));
    }

    public boolean hasExtension(String extension) {
        return extension != null && EXT_TO_MIME.containsKey(extension.toLowerCase(Locale.ROOT));
    }

    public boolean hasMimeType(String mimeType) {
        return mimeType != null && MIME_TO_EXT.containsKey(mimeType.trim().toLowerCase(Locale.ROOT));
    }

    public static String getFileExtensionFromUrl(String url) {
        if (url == null || url.isEmpty()) return "";
        int q = url.indexOf('?');
        if (q >= 0) url = url.substring(0, q);
        int h = url.indexOf('#');
        if (h >= 0) url = url.substring(0, h);
        int slash = url.lastIndexOf('/');
        if (slash >= 0) url = url.substring(slash + 1);
        int dot = url.lastIndexOf('.');
        if (dot < 0) return "";
        String ext = url.substring(dot + 1);
        for (int i = 0; i < ext.length(); i++) {
            char c = ext.charAt(i);
            if (!(Character.isLetterOrDigit(c) || c == '_' || c == '-')) return "";
        }
        return ext;
    }
}
