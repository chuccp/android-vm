package com.nestvm.host.platform;

import com.nestvm.host.NativeBridge;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.graphics.Typeface;

import java.util.HashMap;
import java.util.Map;

/**
 * 字体桥（guest 字体面 -> 宿主真 Android 字体栈）。
 *
 * <p>guest lib 的 Typeface/FontFamily/Paint 只保留 API 形状；创建与文本度量
 * 经 VM intrinsic 请求到本桥。**不能在 guest fiber 栈上直接调宿主 JNI**：
 * ART 的 JNI 入口会用 Java 线程栈边界判定栈溢出（fiber 栈在另一映射上），
 * 实测直接调用会以 pending StackOverflowError abort。因此采用专用宿主线程：
 *
 * <pre>
 *   guest fiber --(native condvar 请求)--> nestvm-font 线程（本类 worker）
 *               &lt;--(nativeFontComplete)----  Typeface/Paint 真实现
 * </pre>
 *
 * worker 只做 Java→native 调用（ART 安全方向），guest 侧只碰 native 队列。
 */
public final class FontBridge {

    // 与 framework/intrinsics/framework_font.cc 的 op 编号一致。
    static final int OP_CREATE_FAMILY = 1;
    static final int OP_CREATE_FILE = 2;
    static final int OP_RESTYLE = 3;
    static final int OP_MEASURE_TEXT = 4;
    static final int OP_FONT_METRICS = 5;
    static final int OP_DRAW_TEXT = 6;
    static final int OP_LIST_SYSTEM_FONTS = 7;
    static final int OP_SHAPE_TEXT_RUN = 8;

    private static final Map<Long, Typeface> TYPEFACES = new HashMap<>();

    /** 字体 worker 线程复用的 Paint，避免每次度量重复设置相同 typeface/字号。 */
    private static final class WorkerPaint {
        final Paint paint;
        long handle = Long.MIN_VALUE;
        float size = -1f;

        WorkerPaint() {
            paint = new Paint(Paint.ANTI_ALIAS_FLAG | Paint.SUBPIXEL_TEXT_FLAG);
            paint.setLinearText(false);
        }

        Paint prepare(long handle, float sizePx) {
            if (this.handle != handle) {
                Typeface tf = handle == 0 ? null : TYPEFACES.get(handle);
                paint.setTypeface(tf);
                this.handle = handle;
            }
            float s = sizePx > 0 ? sizePx : 15f;
            if (this.size != s) {
                paint.setTextSize(s);
                this.size = s;
            }
            return paint;
        }
    }

    private static final ThreadLocal<WorkerPaint> PAINTS = new ThreadLocal<WorkerPaint>() {
        @Override
        protected WorkerPaint initialValue() {
            return new WorkerPaint();
        }
    };
    private static long sNextHandle = 1;
    private static boolean sStarted;

    private FontBridge() {
    }

    /** 启动宿主字体 worker（幂等；MainActivity.onCreate 调用）。 */
    public static void start() {
        synchronized (FontBridge.class) {
            if (sStarted) return;
            sStarted = true;
        }
        Thread t = new Thread(FontBridge::workerLoop, "nestvm-font");
        t.setDaemon(true);
        t.start();
    }

    private static void workerLoop() {
        android.util.Log.i("NestVmFont", "worker started");
        for (;;) {
            long id;
            try {
                id = NativeBridge.nativeFontNextRequest();
            } catch (Throwable t) {
                return;
            }
            if (id == 0) return;
            int op = NativeBridge.nativeFontOp(id);
            int style = NativeBridge.nativeFontStyle(id);
            float size = NativeBridge.nativeFontSize(id);
            long base = NativeBridge.nativeFontBase(id);
            long handle = 0L;
            float width = -1f;
            int[] metrics = null;
            boolean metricsOk = false;
            try {
                switch (op) {
                    case OP_CREATE_FAMILY:
                        handle = createFromFamily(NativeBridge.nativeFontString(id), style);
                        break;
                    case OP_CREATE_FILE:
                        handle = createFromFile(NativeBridge.nativeFontString(id), style);
                        break;
                    case OP_RESTYLE:
                        handle = restyle(base, style);
                        break;
                    case OP_MEASURE_TEXT:
                        width = measureText(base, NativeBridge.nativeFontText(id), size);
                        break;
                    case OP_FONT_METRICS:
                        metrics = new int[5];
                        metricsOk = fontMetrics(base, size, metrics);
                        break;
                    case OP_DRAW_TEXT: {
                        drawTextToBitmap(id, base, size);
                        continue;
                    }
                    case OP_LIST_SYSTEM_FONTS: {
                        listSystemFonts(id);
                        continue;
                    }
                    case OP_SHAPE_TEXT_RUN: {
                        shapeTextRun(id, base, size);
                        continue;
                    }
                    default:
                        break;
                }
            } catch (Throwable ignored) {
            }
            try {
                NativeBridge.nativeFontComplete(id, handle, width, metrics, metricsOk);
            } catch (Throwable t) {
                return;
            }
        }
    }

    private static synchronized long put(Typeface tf) {
        if (tf == null) return 0;
        long handle = sNextHandle++;
        TYPEFACES.put(handle, tf);
        return handle;
    }

    /** 系统字族（family 为空 = 平台默认）。 */
    public static long createFromFamily(String family, int style) {
        try {
            return put(Typeface.create(family, style));
        } catch (Throwable t) {
            return 0;
        }
    }

    /** 字体文件（VM 从 APK font 资源抽取落盘后的路径）。 */
    public static long createFromFile(String path, int style) {
        try {
            Typeface base = Typeface.createFromFile(path);
            return put(style == 0 ? base : Typeface.create(base, style));
        } catch (Throwable t) {
            return 0;
        }
    }

    /** 在已有宿主 Typeface 上做风格化（AOSP Typeface.create(family, style)）。 */
    public static long restyle(long baseHandle, int style) {
        try {
            Typeface base = TYPEFACES.get(baseHandle);
            if (base == null) return createFromFamily(null, style);
            return put(Typeface.create(base, style));
        } catch (Throwable t) {
            return 0;
        }
    }

    public static synchronized Typeface get(long handle) {
        return TYPEFACES.get(handle);
    }

    /** 文本宽度（宿主 Paint；handle=0 → 默认字体）。返回 -1 表示失败。 */
    public static float measureText(long handle, String text, float sizePx) {
        if (text == null) return 0f;
        try {
            return PAINTS.get().prepare(handle, sizePx).measureText(text);
        } catch (Throwable t) {
            return -1f;
        }
    }

    private static void listSystemFonts(long id) {
        StringBuilder table = new StringBuilder();
        try {
            java.util.Set<android.graphics.fonts.Font> fonts =
                    android.graphics.fonts.SystemFonts.getAvailableFonts();
            for (android.graphics.fonts.Font font : fonts) {
                java.io.File file = font.getFile();
                if (file == null) continue;
                android.graphics.fonts.FontStyle style = font.getStyle();
                android.graphics.fonts.FontVariationAxis[] axes = font.getAxes();
                String settings =
                        android.graphics.fonts.FontVariationAxis.toFontVariationSettings(axes);
                table.append(file.getAbsolutePath()).append('\u001f')
                        .append(style != null ? style.getWeight() : 400).append('\u001f')
                        .append(style != null ? style.getSlant() : 0).append('\u001f')
                        .append(font.getTtcIndex()).append('\u001f')
                        .append(settings != null ? settings : "").append('\n');
            }
        } catch (Throwable ignored) {
        }
        try {
            NativeBridge.nativeFontCompleteText(id, 0L, table.toString());
        } catch (Throwable t) {
        }
    }

    private static void shapeTextRun(long id, long base, float sizePx) {
        long glyphCount = 0L;
        String path = "";
        try {
            String text = NativeBridge.nativeFontText(id);
            if (text != null && !text.isEmpty()) {
                Paint paint = PAINTS.get().prepare(base, sizePx);
                android.graphics.text.PositionedGlyphs glyphs =
                        android.graphics.text.TextRunShaper.shapeTextRun(
                                text, 0, text.length(), 0, text.length(),
                                0f, 0f, false, paint);
                if (glyphs != null) {
                    glyphCount = glyphs.glyphCount();
                    if (glyphCount > 0) {
                        android.graphics.fonts.Font font = glyphs.getFont(0);
                        if (font != null && font.getFile() != null) {
                            path = font.getFile().getAbsolutePath();
                        }
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        try {
            NativeBridge.nativeFontCompleteText(id, glyphCount, path);
        } catch (Throwable t) {
        }
    }

    private static int sDrawTextCount;

    /** Canvas(Bitmap).drawText：用宿主真字体把文本光栅化进透明位图并回传像素。 */
    private static void drawTextToBitmap(long id, long base, float sizePx) {
        int width = Math.max(0, NativeBridge.nativeFontWidth(id));
        int height = Math.max(0, NativeBridge.nativeFontHeight(id));
        sDrawTextCount++;
        if ((sDrawTextCount & 15) == 0) {
            android.util.Log.i("NestVmFontAlloc", "drawText=" + sDrawTextCount
                    + " last=" + width + "x" + height);
        }
        int[] pixels = null;
        if (width > 0 && height > 0 && width <= 4096 && height <= 4096
                && (long) width * height <= 4L * 1024 * 1024) {
            try {
                Bitmap bmp = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
                Canvas canvas = new Canvas(bmp);
                Paint p = PAINTS.get().prepare(base, sizePx);
                p.setStyle(Paint.Style.FILL);
                p.setColor(NativeBridge.nativeFontColor(id));
                float scaleX = NativeBridge.nativeFontScaleX(id);
                p.setTextScaleX(scaleX > 0f ? scaleX : 1f);
                int align = NativeBridge.nativeFontAlign(id);
                p.setTextAlign(align == 1 ? Paint.Align.CENTER
                        : align == 2 ? Paint.Align.RIGHT : Paint.Align.LEFT);
                String text = NativeBridge.nativeFontText(id);
                canvas.drawText(text, NativeBridge.nativeFontX(id),
                        NativeBridge.nativeFontY(id), p);
                pixels = new int[width * height];
                bmp.getPixels(pixels, 0, width, 0, 0, width, height);
                bmp.recycle();
            } catch (Throwable t) {
                pixels = null;
            }
        }
        try {
            NativeBridge.nativeFontCompletePixels(id, pixels, width, height);
        } catch (Throwable t) {
            // worker 退出语义：native 端已释放则会忽略未知 id。
        }
    }

    /** FontMetricsInt（top/ascent/descent/bottom/leading 写入 out[0..4]）。 */
    public static boolean fontMetrics(long handle, float sizePx, int[] out) {
        if (out == null || out.length < 5) return false;
        try {
            Paint.FontMetricsInt fm = PAINTS.get().prepare(handle, sizePx).getFontMetricsInt();
            out[0] = fm.top;
            out[1] = fm.ascent;
            out[2] = fm.descent;
            out[3] = fm.bottom;
            out[4] = fm.leading;
            return true;
        } catch (Throwable t) {
            return false;
        }
    }
}
