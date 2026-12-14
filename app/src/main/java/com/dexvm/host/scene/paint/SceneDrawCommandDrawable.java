package com.dexvm.host.scene.paint;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.ColorFilter;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.graphics.RectF;
import android.graphics.drawable.Drawable;
import android.util.Log;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.List;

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

    private static final int[] OP_COUNTS = new int[32];
    private static int opTotal;
    private static int textSamples;

    private final List<Command> commands;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private int alpha = 255;
    private ColorFilter colorFilter;

    private SceneDrawCommandDrawable(List<Command> commands) {
        this.commands = commands;
        paint.setFilterBitmap(true);
    }

    public static SceneDrawCommandDrawable decode(byte[] encoded) {
        if (encoded == null || encoded.length < 4) return null;
        try {
            ByteBuffer in = ByteBuffer.wrap(encoded).order(ByteOrder.LITTLE_ENDIAN);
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
                    int[] pixels = new int[(int) count];
                    for (int i = 0; i < pixels.length; i++) pixels[i] = in.getInt();
                    command.bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
                    command.bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
                } else if (command.op == OP_CLIP_PATH) {
                    long count = Integer.toUnsignedLong(in.getInt());
                    if (count <= 0 || count > 8_000_000L
                            || in.remaining() < count * 4L) {
                        return null;
                    }
                    command.pathCommands = new float[(int) count];
                    for (int i = 0; i < command.pathCommands.length; i++) {
                        command.pathCommands[i] = Float.intBitsToFloat(in.getInt());
                    }
                } else {
                    long ignored = Integer.toUnsignedLong(in.getInt());
                    if (ignored > in.remaining()) return null;
                    in.position(in.position() + (int) ignored);
                }
                commands.add(command);
            }
            if (in.hasRemaining() || commands.isEmpty()) return null;
            return new SceneDrawCommandDrawable(commands);
        } catch (Throwable ignored) {
            return null;
        }
    }

    @Override
    public void draw(Canvas canvas) {
        if (commands.isEmpty() || getBounds().isEmpty()) return;
        int base = canvas.save();
        State state = new State();
        List<State> stack = new ArrayList<>();
        for (Command command : commands) {
            if (command.op >= 0 && command.op < OP_COUNTS.length) OP_COUNTS[command.op]++;
            if (++opTotal % 2000 == 0) {
                StringBuilder summary = new StringBuilder("op-summary total=" + opTotal);
                for (int op = 0; op < OP_COUNTS.length; op++) {
                    if (OP_COUNTS[op] != 0) summary.append(' ').append(op).append('=').append(OP_COUNTS[op]);
                }
                Log.i("DexVmViewDiag", summary.toString());
            }
            switch (command.op) {
                case OP_SAVE:
                case OP_SAVE_LAYER_ALPHA:
                    stack.add(state.copy());
                    if (command.op == OP_SAVE_LAYER_ALPHA) {
                        state.layerAlpha = Math.max(0, Math.min(255, command.i[0]));
                    }
                    break;
                case OP_RESTORE:
                    if (!stack.isEmpty()) state = stack.remove(stack.size() - 1);
                    break;
                case OP_RESTORE_TO_COUNT:
                    while (stack.size() > Math.max(0, command.i[0])) {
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
                case OP_CLIP_RECT:
                    RectF clip = new RectF(command.f[0], command.f[1],
                            command.f[2], command.f[3]);
                    if (state.clip == null) state.clip = clip;
                    else if (!state.clip.intersect(clip)) state.clip.setEmpty();
                    break;
                case OP_CLIP_PATH:
                    state.clipPath = path(command.pathCommands, command.i[0]);
                    break;
                case OP_FILL_RECT:
                    drawRect(canvas, state, command);
                    break;
                case OP_DRAW_TEXT:
                    drawText(canvas, state, command);
                    break;
                case OP_DRAW_BITMAP:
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
                default:
                    if (OP_COUNTS[Math.min(command.op, 31)] < 3) {
                        Log.w("DexVmViewDiag", "op IGNORED op=" + command.op);
                    }
                    break;
            }
        }
        canvas.restoreToCount(base);
    }

    private void drawRect(Canvas canvas, State state, Command command) {
        begin(canvas, state);
        paint.setStyle(Paint.Style.FILL);
        applyColor(command.color);
        canvas.drawRect(command.f[0], command.f[1], command.f[2], command.f[3], paint);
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
        Paint.Align[] aligns = Paint.Align.values();
        paint.setTextAlign(aligns[Math.max(0,
                Math.min(command.i[2], aligns.length - 1))]);
        paint.setLetterSpacing(command.i[3] / 4096f);
        applyColor(command.color);
        if (textSamples++ < 40) {
            Log.i("DexVmViewDiag", "drawText len=" + command.text.length()
                    + " size=" + command.f[0]
                    + " hostWidth=" + paint.measureText(command.text)
                    + " typeface=default");
        }
        canvas.drawText(command.text, command.i[0], command.i[1], paint);
        canvas.restore();
    }

    private void drawBitmap(Canvas canvas, State state, Command command) {
        if (command.bitmap == null) return;
        begin(canvas, state);
        paint.setStyle(Paint.Style.FILL);
        paint.setAlpha(alpha);
        paint.setColorFilter(colorFilter);
        Rect src = new Rect(command.i[2], command.i[3], command.i[4], command.i[5]);
        RectF dst = new RectF(command.f[0], command.f[1], command.f[2], command.f[3]);
        canvas.drawBitmap(command.bitmap, src, dst, paint);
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
        RectF rect = new RectF(command.f[0], command.f[1], command.f[2], command.f[3]);
        float rx = command.i[0] / 4096f;
        float ry = command.i[1] / 4096f;
        canvas.drawRoundRect(rect, rx, ry, paint);
        canvas.restore();
    }

    private void begin(Canvas canvas, State state) {
        if (state.layerAlpha < 255) {
            canvas.saveLayerAlpha(new RectF(getBounds()), state.layerAlpha);
        } else {
            canvas.save();
        }
        canvas.concat(state.matrix);
        if (state.clip != null) canvas.clipRect(state.clip);
        if (state.clipPath != null) canvas.clipPath(state.clipPath);
    }

    private void applyColor(int color) {
        paint.setColor(color);
        paint.setAlpha((Color.alpha(color) * alpha + 127) / 255);
        paint.setColorFilter(colorFilter);
    }

    @Override
    protected void onBoundsChange(Rect bounds) {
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
        final float[] f = new float[4];
        final int[] i = new int[8];
        int color;
        String text;
        Bitmap bitmap;
        float[] pathCommands;

        Matrix matrix() {
            Matrix value = new Matrix();
            value.setValues(new float[] {
                    f[0], f[1], i[0] / 4096f,
                    f[2], f[3], i[1] / 4096f,
                    0f, 0f, 1f
            });
            return value;
        }
    }

    private static final class State {
        final Matrix matrix = new Matrix();
        RectF clip;
        Path clipPath;
        int layerAlpha = 255;

        State copy() {
            State value = new State();
            value.matrix.set(matrix);
            value.clip = clip == null ? null : new RectF(clip);
            value.clipPath = clipPath == null ? null : new Path(clipPath);
            value.layerAlpha = layerAlpha;
            return value;
        }
    }
}
