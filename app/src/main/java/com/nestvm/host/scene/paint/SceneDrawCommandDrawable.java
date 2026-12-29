package com.nestvm.host.scene.paint;

import android.graphics.Bitmap;
import android.graphics.BlurMaskFilter;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.Shader;
import android.graphics.drawable.Drawable;

import com.nestvm.host.scene.model.SceneResource;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;
import java.util.function.IntFunction;

/** Replays a guest View's own Canvas draw commands in their local coordinates. */
public final class SceneDrawCommandDrawable extends Drawable {
    private static final int OP_SAVE = 1;
    private static final int OP_RESTORE = 2;
    private static final int OP_RESTORE_TO_COUNT = 3;
    private static final int OP_TRANSLATE = 4;
    private static final int OP_CONCAT_MATRIX = 5;
    private static final int OP_SET_MATRIX = 6;
    private static final int OP_CLIP_RECT = 7;
    private static final int OP_FILL_RECT = 8;
    private static final int OP_DRAW_TEXT = 9;
    private static final int OP_DRAW_BITMAP = 10;
    private static final int OP_DRAW_LINE = 11;
    private static final int OP_DRAW_CIRCLE = 12;
    private static final int OP_DRAW_ROUND_RECT = 14;
    private static final int OP_SAVE_LAYER_ALPHA = 15;
    private static final int OP_CLIP_PATH = 16;
    private static final int OP_FILL_RECT_GRADIENT = 17;
    private static final int OP_DRAW_IMAGE_RESOURCE = 19;
    private static final int OP_DRAW_ARC = 20;
    private static final int OP_DRAW_PATH = 21;
    private static final int OP_DRAW_PATH_SHADER = 22;
    private static final PorterDuff.Mode[] PORTER_MODES = PorterDuff.Mode.values();
    private static final Paint.Align[] ALIGNS = Paint.Align.values();
    private static final PorterDuffXfermode[] XFERMODES = new PorterDuffXfermode[PORTER_MODES.length];
    static {
        for (int i = 0; i < PORTER_MODES.length; i++) {
            XFERMODES[i] = new PorterDuffXfermode(PORTER_MODES[i]);
        }
    }

    private final List<Command> commands;
    private final IntFunction<Bitmap> bitmapLookup;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int alpha = 255;
    private ColorFilter colorFilter;
    // 绘制期复用状态栈/临时矩形：避免每帧每个 drawable 反复分配 State/ArrayList/RectF。
    private final List<State> stateStack = new ArrayList<>();
    private final List<State> statePool = new ArrayList<>();
    private final RectF layerBounds = new RectF();

    private SceneDrawCommandDrawable(List<Command> commands,
                                     IntFunction<Bitmap> bitmapLookup) {
        this.commands = commands;
        this.bitmapLookup = bitmapLookup;
        paint.setFilterBitmap(true);
    }

    public static SceneDrawCommandDrawable decode(byte[] encoded) {
        return decode(encoded, null, null);
    }

    public static SceneDrawCommandDrawable decode(byte[] encoded,
                                                  IntFunction<SceneResource> resourceLookup) {
        return decode(encoded, resourceLookup, null);
    }

    public static SceneDrawCommandDrawable decode(
            byte[] encoded, IntFunction<SceneResource> resourceLookup,
            IntFunction<Bitmap> bitmapLookup) {
        return decode(encoded, 0, encoded == null ? 0 : encoded.length,
                resourceLookup, bitmapLookup);
    }

    public static SceneDrawCommandDrawable decode(
            byte[] encoded, int offset, int length,
            IntFunction<SceneResource> resourceLookup,
            IntFunction<Bitmap> bitmapLookup) {
        if (encoded == null || length < 4) return null;
        try {
            ByteBuffer in = ByteBuffer.wrap(encoded, offset, length).slice()
                    .order(ByteOrder.LITTLE_ENDIAN);
            List<Command> commands = new ArrayList<>();
            while (in.remaining() >= 56) {
                Command command = new Command();
                command.op = in.get() & 0xFF;
                in.get();
                in.getShort();
                for (int i = 0; i < 4; i++) command.f[i] = in.getFloat();
                for (int i = 0; i < 8; i++) command.i[i] = in.getInt();
                command.color = in.getInt();
                if (command.op == OP_DRAW_TEXT) {
                    int bytes = in.getShort() & 0xFFFF;
                    if ((bytes & 1) != 0 || in.remaining() < bytes) return null;
                    char[] chars = new char[bytes / 2];
                    for (int i = 0; i < chars.length; i++) chars[i] = in.getChar();
                    command.text = new String(chars);
                } else if (command.op == OP_DRAW_BITMAP) {
                    long count = Integer.toUnsignedLong(in.getInt());
                    int width = command.i[0];
                    int height = command.i[1];
                    if (width <= 0 || height <= 0
                            || count != (long) width * height
                            || count > 16_777_216L
                            || in.remaining() < count * 4L) {
                        return null;
                    }
                    if (count > 500_000L) {
                        StackTraceElement[] st = new Throwable().getStackTrace();
                        StringBuilder sb = new StringBuilder();
                        for (int i = 0; i < Math.min(6, st.length); i++) sb.append(st[i].getClassName()).append('.').append(st[i].getMethodName()).append(':').append(st[i].getLineNumber()).append(' ');
                        android.util.Log.w("NestVmBigBmp", "op-draw-bitmap " + width + "x" + height + " " + sb);
                    }
                    command.bitmap = SceneBitmapCodec.decodeArgbInts(
                            in, width, height, (int) count);
                } else if (command.op == OP_DRAW_IMAGE_RESOURCE) {
                    long ignored = Integer.toUnsignedLong(in.getInt());
                    if (ignored > in.remaining()) return null;
                    in.position(in.position() + (int) ignored);
                    if (bitmapLookup == null && resourceLookup != null) {
                        command.bitmap = SceneBitmapCodec.decode(
                                resourceLookup.apply(command.i[6]));
                    }
                } else if (command.op == OP_FILL_RECT_GRADIENT) {
                    long count = Integer.toUnsignedLong(in.getInt());
                    int stopCount = command.i[3];
                    if (stopCount < 2 || stopCount > 64 || count < 10
                            || count != 10L + 2L * stopCount
                            || in.remaining() < count * 4L) {
                        return null;
                    }
                    int[] words = new int[(int) count];
                    for (int i = 0; i < words.length; i++) words[i] = in.getInt();
                    command.shaderParams = new float[4];
                    for (int i = 0; i < 4; i++) {
                        command.shaderParams[i] = Float.intBitsToFloat(words[i]);
                    }
                    command.shaderMatrix = new float[6];
                    for (int i = 0; i < 6; i++) {
                        command.shaderMatrix[i] = Float.intBitsToFloat(words[4 + i]);
                    }
                    command.gradientColors = new int[stopCount];
                    command.gradientPositions = new float[stopCount];
                    for (int i = 0; i < stopCount; i++) {
                        command.gradientColors[i] = words[10 + i];
                        command.gradientPositions[i] =
                                Float.intBitsToFloat(words[10 + stopCount + i]);
                    }
                } else if (command.op == OP_CLIP_PATH || command.op == OP_DRAW_PATH) {
                    long count = Integer.toUnsignedLong(in.getInt());
                    if (count <= 0 || count > 8_000_000L
                            || in.remaining() < count * 4L) {
                        return null;
                    }
                    command.pathCommands = new float[(int) count];
                    for (int i = 0; i < command.pathCommands.length; i++) {
                        command.pathCommands[i] = Float.intBitsToFloat(in.getInt());
                    }
                } else if (command.op == OP_DRAW_PATH_SHADER) {
                    long count = Integer.toUnsignedLong(in.getInt());
                    int pathCount = command.i[7];
                    if (pathCount <= 0 || count != (long) pathCount + 6L
                            || in.remaining() < count * 4L) {
                        return null;
                    }
                    float[] words = new float[(int) count];
                    for (int i = 0; i < words.length; i++) {
                        words[i] = Float.intBitsToFloat(in.getInt());
                    }
                    command.pathCommands = new float[pathCount];
                    System.arraycopy(words, 0, command.pathCommands, 0, pathCount);
                    command.shaderMatrix = new float[6];
                    System.arraycopy(words, pathCount, command.shaderMatrix, 0, 6);
                    if (bitmapLookup == null && resourceLookup != null) {
                        command.bitmap = SceneBitmapCodec.decode(
                                resourceLookup.apply(command.i[6]));
                    }
                } else {
                    long ignored = Integer.toUnsignedLong(in.getInt());
                    if (ignored > in.remaining()) return null;
                    in.position(in.position() + (int) ignored);
                }
                command.pathFillType = command.op == OP_CLIP_PATH
                        ? command.i[0] : command.i[5];
                commands.add(command);
            }
            if (in.hasRemaining() || commands.isEmpty()) return null;
            return new SceneDrawCommandDrawable(commands, bitmapLookup);
        } catch (Throwable t) {
            return null;
        }
    }

    /** 原始位图命令（OP_DRAW_BITMAP）内联解码的 Bitmap 总字节数（用于缓存预算）。 */
    long ownedBitmapBytes() {
        long bytes = 0;
        for (Command c : commands) {
            Bitmap b = c.bitmap;
            if (b != null && !b.isRecycled()) bytes += b.getByteCount();
        }
        return bytes;
    }

    /** 回收本 drawable 独占的内联解码位图；被缓存淘汰/资源失效时调用，避免 native 像素常驻。 */
    void releaseOwnedBitmaps() {
        for (Command c : commands) {
            Bitmap b = c.bitmap;
            c.bitmap = null;
            if (b != null && !b.isRecycled()) b.recycle();
        }
    }

    String describe() {
        java.util.HashMap<Integer, Integer> hist = new java.util.HashMap<>();
        StringBuilder sample = new StringBuilder();
        for (Command c : commands) {
            hist.merge(c.op, 1, Integer::sum);
            if (sample.length() < 2200 && (c.op == OP_DRAW_TEXT || c.op == OP_DRAW_BITMAP
                    || c.op == OP_FILL_RECT || c.op == OP_FILL_RECT_GRADIENT
                    || c.op == OP_SAVE_LAYER_ALPHA)) {
                sample.append("[op=").append(c.op);
                if (c.op == OP_DRAW_TEXT) sample.append(" t=").append(c.text.length() > 12 ? c.text.substring(0, 12) : c.text);
                if (c.op == OP_DRAW_BITMAP) sample.append(" bmp=").append(c.i[0]).append("x").append(c.i[1])
                        .append("@").append(Math.round(c.f[0])).append(",").append(Math.round(c.f[1]))
                        .append(",").append(Math.round(c.f[2])).append(",").append(Math.round(c.f[3]));
                if (c.op == OP_FILL_RECT || c.op == OP_FILL_RECT_GRADIENT)
                    sample.append(" f=").append(Math.round(c.f[0])).append(",").append(Math.round(c.f[1])).append(",").append(Math.round(c.f[2])).append(",").append(Math.round(c.f[3]));
                if (c.op == OP_SAVE_LAYER_ALPHA) sample.append(" a=").append(c.i[0]).append(" f=").append(Math.round(c.f[0])).append(",").append(Math.round(c.f[1])).append(",").append(Math.round(c.f[2])).append(",").append(Math.round(c.f[3]));
                sample.append(" col=").append(Integer.toHexString(c.color)).append("] ");
            }
        }
        return "n=" + commands.size() + " hist=" + hist + " sample=" + sample;
    }

    private State acquireState() {
        if (!statePool.isEmpty()) {
            State value = statePool.remove(statePool.size() - 1);
            value.reset();
            return value;
        }
        return new State();
    }

    private void releaseState(State value) {
        if (statePool.size() < 256) statePool.add(value);
    }

    @Override
    public void draw(Canvas canvas) {
        if (commands.isEmpty() || getBounds().isEmpty()) return;
        int base = canvas.save();
        State state = acquireState();
        final List<State> stack = stateStack;
        stack.clear();
        for (Command command : commands) {
            switch (command.op) {
                case OP_SAVE:
                case OP_SAVE_LAYER_ALPHA: {
                    State saved = acquireState();
                    saved.copyFrom(state);
                    stack.add(saved);
                    if (command.op == OP_SAVE_LAYER_ALPHA) {
                        state.layerAlpha = Math.max(0, Math.min(255, command.i[0]));
                    }
                    break;
                }
                case OP_RESTORE:
                    if (!stack.isEmpty()) {
                        releaseState(state);
                        state = stack.remove(stack.size() - 1);
                    }
                    break;
                case OP_RESTORE_TO_COUNT:
                    while (stack.size() > Math.max(0, command.i[0])) {
                        releaseState(state);
                        state = stack.remove(stack.size() - 1);
                    }
                    break;
                case OP_TRANSLATE:
                    state.matrix.preTranslate(command.f[0], command.f[1]);
                    break;
                case OP_CONCAT_MATRIX:
                    state.matrix.preConcat(command.matrix());
                    break;
                case OP_SET_MATRIX:
                    state.matrix.set(command.matrix());
                    break;
                case OP_CLIP_RECT: {
                    // clipRect 在命令发生时按当前矩阵映射到节点局部（设备）坐标，
                    // 后续 concat 缩放不会再缩小剪裁区。
                    RectF clip = state.clipTmp;
                    clip.set(command.f[0], command.f[1], command.f[2], command.f[3]);
                    state.matrix.mapRect(clip);
                    if (state.clip == null) {
                        state.ownClip.set(clip);
                        state.clip = state.ownClip;
                    } else if (!state.clip.intersect(clip)) {
                        state.clip.setEmpty();
                    }
                    break;
                }
                case OP_CLIP_PATH:
                    state.clipPath = command.path();
                    break;
                case OP_FILL_RECT:
                    drawRect(canvas, state, command);
                    break;
                case OP_FILL_RECT_GRADIENT:
                    drawGradientRect(canvas, state, command);
                    break;
                case OP_DRAW_TEXT:
                    drawText(canvas, state, command);
                    break;
                case OP_DRAW_BITMAP:
                case OP_DRAW_IMAGE_RESOURCE:
                    drawBitmap(canvas, state, command);
                    break;
                case OP_DRAW_LINE:
                    drawLine(canvas, state, command);
                    break;
                case OP_DRAW_CIRCLE:
                    drawCircle(canvas, state, command);
                    break;
                case OP_DRAW_ROUND_RECT:
                    drawRoundRect(canvas, state, command);
                    break;
                case OP_DRAW_ARC:
                    drawArc(canvas, state, command);
                    break;
                case OP_DRAW_PATH:
                    drawPath(canvas, state, command);
                    break;
                case OP_DRAW_PATH_SHADER:
                    drawPathShader(canvas, state, command);
                    break;
                default:
                    break;
            }
        }
        canvas.restoreToCount(base);
        releaseState(state);
        for (int i = stack.size() - 1; i >= 0; i--) releaseState(stack.get(i));
        stack.clear();
    }

    private void drawRect(Canvas canvas, State state, Command command) {
        begin(canvas, state);
        paint.setStyle(Paint.Style.FILL);
        applyColor(command.color);
        canvas.drawRect(command.f[0], command.f[1], command.f[2], command.f[3], paint);
        canvas.restore();
    }

    /** AOSP Canvas.drawRect(rect, paint) + Paint.shader/locMatrix/xfermode 语义。 */
    private void drawGradientRect(Canvas canvas, State state, Command command) {
        if (command.gradientColors == null || command.shaderParams == null) return;
        int gradientType = command.i[0];
        int tileMode = command.i[1];
        int blendMode = command.i[2];
        Shader shader = command.gradientShader(gradientType, tileMode);
        if (shader == null) return;
        if (command.i[4] != 0 && command.shaderMatrix != null) {
            shader.setLocalMatrix(command.shaderLocalMatrix());
        }
        begin(canvas, state);
        paint.setStyle(Paint.Style.FILL);
        paint.setAlpha(alpha);
        paint.setColorFilter(colorFilter);
        paint.setColor(Color.BLACK);
        paint.setShader(shader);
        paint.setXfermode(blendMode >= 0 && blendMode < XFERMODES.length
                ? XFERMODES[blendMode] : null);
        canvas.drawRect(command.f[0], command.f[1], command.f[2], command.f[3], paint);
        paint.setShader(null);
        paint.setXfermode(null);
        canvas.restore();
    }

    private static Path path(float[] commands, int fillType) {
        if (commands == null || commands.length == 0) return null;
        Path path = new Path();
        path.setFillType(fillType == 1 || fillType == 3
                ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
        int cursor = 0;
        while (cursor < commands.length) {
            int verb = (int) commands[cursor++];
            if (verb == 0 && cursor + 1 < commands.length) {
                path.moveTo(commands[cursor++], commands[cursor++]);
            } else if (verb == 1 && cursor + 1 < commands.length) {
                path.lineTo(commands[cursor++], commands[cursor++]);
            } else if (verb == 2 && cursor + 3 < commands.length) {
                path.quadTo(commands[cursor++], commands[cursor++],
                        commands[cursor++], commands[cursor++]);
            } else if (verb == 3 && cursor + 5 < commands.length) {
                path.cubicTo(commands[cursor++], commands[cursor++],
                        commands[cursor++], commands[cursor++],
                        commands[cursor++], commands[cursor++]);
            } else if (verb == 4) {
                path.close();
            } else {
                break;
            }
        }
        return path;
    }

    private void drawText(Canvas canvas, State state, Command command) {
        if (command.text == null || command.text.isEmpty()) return;
        begin(canvas, state);
        paint.setStyle(Paint.Style.FILL);
        paint.setTextSize(command.f[0]);
        paint.setTextAlign(ALIGNS[Math.max(0,
                Math.min(command.i[2], ALIGNS.length - 1))]);
        paint.setLetterSpacing(command.i[3] / 4096f);
        applyColor(command.color);
        canvas.drawText(command.text, command.i[0], command.i[1], paint);
        canvas.restore();
    }

    private Bitmap bitmapFor(Command command) {
        return bitmapLookup != null ? bitmapLookup.apply(command.i[6]) : command.bitmap;
    }

    private void drawBitmap(Canvas canvas, State state, Command command) {
        Bitmap bitmap = command.op == OP_DRAW_IMAGE_RESOURCE
                ? bitmapFor(command) : command.bitmap;
        if (bitmap == null) {
            if (SceneCanvasRenderer.DEBUG_TRACE) {
                android.util.Log.i("NestVmBgTrace", "cmd-bm-miss op=" + command.op
                        + " rid=" + command.i[6] + " inline=" + (command.bitmap != null));
            }
            return;
        }
        begin(canvas, state);
        paint.setStyle(Paint.Style.FILL);
        // i[7] 低 21 位打包 Paint 对 drawBitmap 的 alpha / ColorFilter / xfermode
        // （bit20 置位表示新编码；老命令为 0 按默认 SRC_OVER 不透明绘制）。
        int bitmapAlpha = 255;
        int filterMode = -1;
        int blendMode = -1;
        int flags = command.i[7];
        if ((flags & 0x100000) != 0) {
            bitmapAlpha = flags & 0xff;
            filterMode = ((flags >> 8) & 0x1f) - 1;
            blendMode = ((flags >> 13) & 0x1f) - 1;
        }
        paint.setAlpha((alpha * bitmapAlpha + 127) / 255);
        ColorFilter filter = colorFilter;
        if (filterMode >= 0 && filterMode < PORTER_MODES.length) {
            if (command.cachedFilter == null
                    || command.cachedFilterColor != command.color
                    || command.cachedFilterMode != filterMode) {
                command.cachedFilter = new PorterDuffColorFilter(
                        command.color, PORTER_MODES[filterMode]);
                command.cachedFilterColor = command.color;
                command.cachedFilterMode = filterMode;
            }
            filter = command.cachedFilter;
        }
        paint.setColorFilter(filter);
        paint.setXfermode(blendMode >= 0 && blendMode < XFERMODES.length
                ? XFERMODES[blendMode] : null);
        canvas.drawBitmap(bitmap, command.srcRect(), command.dstRect(), paint);
        paint.setXfermode(null);
        canvas.restore();
    }

    private void drawLine(Canvas canvas, State state, Command command) {
        begin(canvas, state);
        paint.setStyle(Paint.Style.STROKE);
        paint.setStrokeWidth(command.i[0] / 4096f);
        paint.setStrokeCap(command.i[1] == 1 ? Paint.Cap.ROUND
                : command.i[1] == 2 ? Paint.Cap.SQUARE : Paint.Cap.BUTT);
        applyColor(command.color);
        canvas.drawLine(command.f[0], command.f[1], command.f[2], command.f[3], paint);
        canvas.restore();
    }

    private void drawCircle(Canvas canvas, State state, Command command) {
        begin(canvas, state);
        int style = command.i[2];
        paint.setStyle(style == 1 ? Paint.Style.STROKE
                : style == 2 ? Paint.Style.FILL_AND_STROKE : Paint.Style.FILL);
        if (style != 0) paint.setStrokeWidth(command.i[1] / 4096f);
        applyColor(command.color);
        canvas.drawCircle(command.f[0], command.f[1], command.f[2], paint);
        canvas.restore();
    }

    private void drawRoundRect(Canvas canvas, State state, Command command) {
        begin(canvas, state);
        int style = command.i[4];
        paint.setStyle(style == 1 ? Paint.Style.STROKE
                : style == 2 ? Paint.Style.FILL_AND_STROKE : Paint.Style.FILL);
        if (style != 0) paint.setStrokeWidth(command.i[3] / 4096f);
        applyColor(command.color);
        RectF rect = command.rectF();
        float rx = command.i[0] / 4096f;
        float ry = command.i[1] / 4096f;
        canvas.drawRoundRect(rect, rx, ry, paint);
        canvas.restore();
    }

    private void drawArc(Canvas canvas, State state, Command command) {
        begin(canvas, state);
        int style = command.i[5];
        paint.setStyle(style == 1 ? Paint.Style.STROKE
                : style == 2 ? Paint.Style.FILL_AND_STROKE : Paint.Style.FILL);
        if (style != 0) paint.setStrokeWidth(command.i[4] / 4096f);
        int cap = command.i[6];
        paint.setStrokeCap(cap == 1 ? Paint.Cap.ROUND
                : cap == 2 ? Paint.Cap.SQUARE : Paint.Cap.BUTT);
        applyColor(command.color);
        RectF oval = command.rectF();
        float startAngle = Float.intBitsToFloat(command.i[0]);
        float sweepAngle = Float.intBitsToFloat(command.i[1]);
        canvas.drawArc(oval, startAngle, sweepAngle, command.i[2] != 0, paint);
        canvas.restore();
    }

    /** AOSP Canvas.drawPath(Path, paint)：矢量路径由宿主 Canvas 直接描绘。 */
    private void drawPath(Canvas canvas, State state, Command command) {
        Path shape = command.path();
        if (shape == null) return;
        begin(canvas, state);
        int style = command.i[0];
        paint.setStyle(style == 1 ? Paint.Style.STROKE
                : style == 2 ? Paint.Style.FILL_AND_STROKE : Paint.Style.FILL);
        if (style != 0) paint.setStrokeWidth(command.i[1] / 4096f);
        paint.setStrokeCap(command.i[2] == 1 ? Paint.Cap.ROUND
                : command.i[2] == 2 ? Paint.Cap.SQUARE : Paint.Cap.BUTT);
        paint.setStrokeJoin(command.i[3] == 1 ? Paint.Join.ROUND
                : command.i[3] == 2 ? Paint.Join.BEVEL : Paint.Join.MITER);
        paint.setAntiAlias(command.i[4] != 0);
        applyColor(command.color);
        float blurRadius = command.f[0];
        int blurStyle = command.i[6];
        int blendMode = command.i[7];
        if (blurRadius > 0f) {
            BlurMaskFilter.Blur[] styles = BlurMaskFilter.Blur.values();
            paint.setMaskFilter(new BlurMaskFilter(blurRadius,
                    blurStyle >= 0 && blurStyle < styles.length
                            ? styles[blurStyle] : BlurMaskFilter.Blur.NORMAL));
        }
        if (blendMode >= 0 && blendMode < XFERMODES.length) {
            paint.setXfermode(XFERMODES[blendMode]);
        }
        canvas.drawPath(shape, paint);
        paint.setMaskFilter(null);
        paint.setXfermode(null);
        canvas.restore();
    }

    /** AOSP Canvas.drawPath(Path, paint) + Paint BitmapShader（圆角图片）。 */
    private void drawPathShader(Canvas canvas, State state, Command command) {
        Path shape = command.path();
        Bitmap bitmap = bitmapFor(command);
        if (shape == null || bitmap == null || command.shaderMatrix == null) {
            return;
        }
        begin(canvas, state);
        int style = command.i[0];
        paint.setStyle(style == 1 ? Paint.Style.STROKE
                : style == 2 ? Paint.Style.FILL_AND_STROKE : Paint.Style.FILL);
        if (style != 0) paint.setStrokeWidth(command.i[1] / 4096f);
        paint.setStrokeCap(command.i[2] == 1 ? Paint.Cap.ROUND
                : command.i[2] == 2 ? Paint.Cap.SQUARE : Paint.Cap.BUTT);
        paint.setStrokeJoin(command.i[3] == 1 ? Paint.Join.ROUND
                : command.i[3] == 2 ? Paint.Join.BEVEL : Paint.Join.MITER);
        paint.setAntiAlias(command.i[4] != 0);
        BitmapShader shader = command.bitmapShader(bitmap);
        shader.setLocalMatrix(command.shaderLocalMatrix());
        applyColor(command.color);
        paint.setShader(shader);
        paint.setFilterBitmap(true);
        canvas.drawPath(shape, paint);
        paint.setShader(null);
        paint.setFilterBitmap(false);
        canvas.restore();
    }

    private static Shader.TileMode tileMode(int mode) {
        return mode == 1 ? Shader.TileMode.REPEAT
                : mode == 2 ? Shader.TileMode.MIRROR : Shader.TileMode.CLAMP;
    }

    private void begin(Canvas canvas, State state) {
        if (state.layerAlpha < 255) {
            canvas.saveLayerAlpha(layerBounds, state.layerAlpha);
        } else {
            canvas.save();
        }
        if (state.clip != null) canvas.clipRect(state.clip);
        canvas.concat(state.matrix);
        if (state.clipPath != null) canvas.clipPath(state.clipPath);
    }

    private void applyColor(int color) {
        paint.setColor(color);
        paint.setAlpha((Color.alpha(color) * alpha + 127) / 255);
        paint.setColorFilter(colorFilter);
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
        if (bounds != null) layerBounds.set(bounds);
        invalidateSelf();
    }

    @Override
    public void setAlpha(int value) {
        alpha = Math.max(0, Math.min(value, 255));
        invalidateSelf();
    }

    @Override
    public void setColorFilter(ColorFilter value) {
        colorFilter = value;
        invalidateSelf();
    }

    @Override
    public int getOpacity() {
        return PixelFormat.TRANSLUCENT;
    }

    private static final class Command {
        int op;
        int pathFillType;
        final float[] f = new float[4];
        final int[] i = new int[8];
        int color;
        String text;
        Bitmap bitmap;
        float[] pathCommands;
        float[] shaderParams;
        float[] shaderMatrix;
        int[] gradientColors;
        float[] gradientPositions;
        // 解析后按需构建并跨帧复用：命令内容解码后不可变。
        private Path cachedPath;
        private boolean pathBuilt;
        private Matrix cachedMatrix;
        private float[] localValues;
        private Matrix cachedShaderLocal;
        private BitmapShader cachedShader;
        private Bitmap cachedShaderBitmap;
        private int cachedShaderTileX = -1, cachedShaderTileY = -1;
        private Shader cachedGradient;
        private int cachedGradientType = -1, cachedGradientTile = -1;
        private Rect cachedSrc;
        private RectF cachedDst;
        private RectF cachedRectF;
        private PorterDuffColorFilter cachedFilter;
        private int cachedFilterColor;
        private int cachedFilterMode = -2;

        Matrix matrix() {
            if (cachedMatrix == null) {
                cachedMatrix = new Matrix();
                cachedMatrix.setValues(matrixValues());
            }
            return cachedMatrix;
        }

        private float[] matrixValues() {
            if (localValues == null) {
                localValues = new float[9];
            }
            localValues[0] = f[0];
            localValues[1] = f[1];
            localValues[2] = i[0] / 4096f;
            localValues[3] = f[2];
            localValues[4] = f[3];
            localValues[5] = i[1] / 4096f;
            localValues[6] = 0f;
            localValues[7] = 0f;
            localValues[8] = 1f;
            return localValues;
        }

        Path path() {
            if (!pathBuilt) {
                cachedPath = SceneDrawCommandDrawable.path(pathCommands, pathFillType);
                pathBuilt = true;
            }
            return cachedPath;
        }

        Matrix shaderLocalMatrix() {
            if (cachedShaderLocal == null) {
                float[] v = shaderMatrix;
                cachedShaderLocal = new Matrix();
                cachedShaderLocal.setValues(new float[] {
                        v[0], v[2], v[4],
                        v[1], v[3], v[5],
                        0f, 0f, 1f
                });
            }
            return cachedShaderLocal;
        }

        BitmapShader bitmapShader(Bitmap bitmap) {
            int tx = Math.round(f[2]);
            int ty = Math.round(f[3]);
            if (cachedShader == null || cachedShaderBitmap != bitmap) {
                cachedShaderBitmap = bitmap;
                cachedShaderTileX = tx;
                cachedShaderTileY = ty;
                cachedShader = new BitmapShader(bitmap, tileMode(tx), tileMode(ty));
            } else if (cachedShaderTileX != tx || cachedShaderTileY != ty) {
                cachedShaderTileX = tx;
                cachedShaderTileY = ty;
                cachedShader = new BitmapShader(bitmap, tileMode(tx), tileMode(ty));
            }
            return cachedShader;
        }

        Shader gradientShader(int gradientType, int tileMode) {
            if (cachedGradient != null && cachedGradientType == gradientType
                    && cachedGradientTile == tileMode) {
                return cachedGradient;
            }
            Shader.TileMode tile = tileMode == 1 ? Shader.TileMode.REPEAT
                    : tileMode == 2 ? Shader.TileMode.MIRROR : Shader.TileMode.CLAMP;
            Shader shader = null;
            if (gradientType == 1) {
                shader = new LinearGradient(shaderParams[0], shaderParams[1],
                        shaderParams[2], shaderParams[3],
                        gradientColors, gradientPositions, tile);
            } else if (gradientType == 2) {
                shader = new RadialGradient(shaderParams[0], shaderParams[1],
                        shaderParams[2], gradientColors,
                        gradientPositions, tile);
            }
            cachedGradient = shader;
            cachedGradientType = gradientType;
            cachedGradientTile = tileMode;
            return shader;
        }

        Rect srcRect() {
            if (cachedSrc == null) {
                cachedSrc = new Rect(i[2], i[3], i[4], i[5]);
            }
            return cachedSrc;
        }

        RectF dstRect() {
            if (cachedDst == null) {
                cachedDst = new RectF(f[0], f[1], f[2], f[3]);
            }
            return cachedDst;
        }

        RectF rectF() {
            if (cachedRectF == null) {
                cachedRectF = new RectF();
            }
            cachedRectF.set(f[0], f[1], f[2], f[3]);
            return cachedRectF;
        }
    }

    private static final class State {
        final Matrix matrix = new Matrix();
        final RectF ownClip = new RectF();
        final RectF clipTmp = new RectF();
        RectF clip;
        Path clipPath;
        int layerAlpha = 255;

        void reset() {
            matrix.reset();
            clip = null;
            clipPath = null;
            layerAlpha = 255;
        }

        void copyFrom(State source) {
            matrix.set(source.matrix);
            if (source.clip == null) {
                clip = null;
            } else {
                ownClip.set(source.clip);
                clip = ownClip;
            }
            clipPath = source.clipPath;
            layerAlpha = source.layerAlpha;
        }
    }
}
