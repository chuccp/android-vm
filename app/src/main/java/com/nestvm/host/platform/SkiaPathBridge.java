package com.nestvm.host.platform;

import com.nestvm.host.NativeBridge;

import android.graphics.Bitmap;
import android.graphics.BitmapShader;
import android.graphics.Canvas;
import android.graphics.LinearGradient;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffColorFilter;
import android.graphics.PorterDuffXfermode;
import android.graphics.RadialGradient;
import android.graphics.Shader;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;

/**
 * Device-local Skia worker for guest Path boolean and raster operations.
 *
 * Guest fibers only wait on the native queue; all Android graphics calls run
 * on this ordinary Java worker thread.
 */
public final class SkiaPathBridge {
    private static final int OP_BOOLEAN = 1;
    private static final int OP_RASTERIZE = 2;
    private static final int OP_DECODE_IMAGE = 3;
    private static boolean sStarted;
    private static boolean sLoggedBoolean;
    private static boolean sLoggedRaster;

    private SkiaPathBridge() {
    }

    public static void start() {
        synchronized (SkiaPathBridge.class) {
            if (sStarted) return;
            sStarted = true;
        }
        Thread worker = new Thread(SkiaPathBridge::workerLoop, "nestvm-skia-path");
        worker.setDaemon(true);
        worker.start();
    }

    private static void workerLoop() {
        android.util.Log.i("NestVmSkia", "worker started");
        for (;;) {
            long id;
            try {
                id = NativeBridge.nativeSkiaPathNextRequest();
                if (id == 0L) return;
                byte[] request = NativeBridge.nativeSkiaPathRequest(id);
                byte[] response = handleRequest(request);
                NativeBridge.nativeSkiaPathComplete(id, response);
            } catch (Throwable error) {
                android.util.Log.e("NestVmSkia", "worker died", error);
                return;
            }
        }
    }

    private static byte[] handleRequest(byte[] request) {
        ByteArrayOutputStream output = new ByteArrayOutputStream();
        DataOutputStream response = new DataOutputStream(output);
        try {
            DataInputStream input = new DataInputStream(new ByteArrayInputStream(request));
            int op = input.readUnsignedByte();
            if (op == OP_DECODE_IMAGE) {
                int sample = input.readInt();
                int justBounds = input.readInt();
                int length = input.readInt();
                if (length < 0 || length > 64_000_000) {
                    throw new IllegalArgumentException("bad image length");
                }
                byte[] data = new byte[length];
                input.readFully(data);
                android.graphics.BitmapFactory.Options opts =
                        new android.graphics.BitmapFactory.Options();
                opts.inSampleSize = Math.max(1, sample);
                opts.inJustDecodeBounds = justBounds != 0;
                opts.inPreferredConfig = Bitmap.Config.ARGB_8888;
                Bitmap decoded = android.graphics.BitmapFactory.decodeByteArray(
                        data, 0, length, opts);
                if (opts.outWidth <= 0 || opts.outHeight <= 0) {
                    response.writeByte(0);
                    response.writeInt(0);
                    response.writeInt(0);
                    response.writeInt(0);
                    response.writeInt(0);
                    response.writeInt(0);
                    return output.toByteArray();
                }
                response.writeByte(1);
                response.writeInt(opts.outWidth);
                response.writeInt(opts.outHeight);
                if (justBounds != 0 || decoded == null) {
                    response.writeInt(0);
                    response.writeInt(0);
                    response.writeInt(0);
                } else {
                    int w = decoded.getWidth();
                    int h = decoded.getHeight();
                    int[] pixels = new int[w * h];
                    decoded.getPixels(pixels, 0, w, 0, 0, w, h);
                    response.writeInt(w);
                    response.writeInt(h);
                    response.writeInt(pixels.length);
                    for (int pixel : pixels) response.writeInt(pixel);
                    decoded.recycle();
                }
                return output.toByteArray();
            }
            float[] pathA = readFloats(input);
            int fillA = input.readInt();
            if (op == OP_BOOLEAN) {
                float[] pathB = readFloats(input);
                int fillB = input.readInt();
                int pathOp = input.readInt();
                Path first = decode(pathA, fillA);
                Path second = decode(pathB, fillB);
                Path result = new Path();
                boolean ok = result.op(first, second, Path.Op.values()[pathOp]);
                if (!sLoggedBoolean) {
                    sLoggedBoolean = true;
                    android.util.Log.i("NestVmSkia",
                            "boolean op=" + pathOp + " ok=" + ok);
                }
                response.writeByte(ok ? 1 : 0);
                float[] encoded = ok ? encodeApproximate(result) : new float[0];
                writeFloats(response, encoded);
            } else if (op == OP_RASTERIZE) {
                int left = input.readInt();
                int top = input.readInt();
                int width = input.readInt();
                int height = input.readInt();
                int color = input.readInt();
                float stroke = input.readFloat();
                int style = input.readInt();
                int cap = input.readInt();
                int join = input.readInt();
                boolean antiAlias = input.readInt() != 0;
                int shaderType = input.readInt();
                float[] shaderParams = new float[4];
                for (int i = 0; i < shaderParams.length; i++) {
                    shaderParams[i] = input.readFloat();
                }
                int colorCount = input.readInt();
                if (colorCount < 0 || colorCount > 1024) {
                    throw new IllegalArgumentException("bad gradient colors");
                }
                int[] colors = new int[colorCount];
                for (int i = 0; i < colors.length; i++) colors[i] = input.readInt();
                float[] positions = readFloats(input);
                int tileMode = input.readInt();
                int blendMode = input.readInt();
                boolean hasColorFilter = input.readInt() != 0;
                int filterColor = input.readInt();
                int filterMode = input.readInt();
                int bitmapWidth = input.readInt();
                int bitmapHeight = input.readInt();
                float[] bitmapMatrixValues = new float[6];
                for (int i = 0; i < bitmapMatrixValues.length; i++) {
                    bitmapMatrixValues[i] = input.readFloat();
                }
                int tileModeX = input.readInt();
                int tileModeY = input.readInt();
                int bitmapPixelCount = input.readInt();
                int[] bitmapPixels = null;
                if (shaderType == 3 && bitmapWidth > 0 && bitmapHeight > 0
                        && bitmapPixelCount == bitmapWidth * bitmapHeight
                        && bitmapPixelCount <= 16 * 1024 * 1024) {
                    bitmapPixels = new int[bitmapPixelCount];
                    for (int i = 0; i < bitmapPixelCount; i++) {
                        bitmapPixels[i] = input.readInt();
                    }
                }
                boolean hasLocalMatrix = input.readInt() != 0;
                float[] localMatrixValues = new float[6];
                for (int i = 0; i < localMatrixValues.length; i++) {
                    localMatrixValues[i] = input.readFloat();
                }
                float maskBlurRadius = input.readFloat();
                int maskBlurStyle = input.readInt();
                Path path = decode(pathA, fillA);
                Bitmap textureToRecycle = null;
                Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
                Canvas canvas = new Canvas(bitmap);
                Paint paint = new Paint();
                paint.setAntiAlias(antiAlias);
                paint.setColor(color);
                paint.setStrokeWidth(stroke);
                paint.setStyle(Paint.Style.values()[Math.max(0,
                        Math.min(style, Paint.Style.values().length - 1))]);
                paint.setStrokeCap(Paint.Cap.values()[Math.max(0,
                        Math.min(cap, Paint.Cap.values().length - 1))]);
                paint.setStrokeJoin(Paint.Join.values()[Math.max(0,
                        Math.min(join, Paint.Join.values().length - 1))]);
                Shader.TileMode[] tileModes = Shader.TileMode.values();
                Shader.TileMode tile = tileModes[Math.max(0,
                        Math.min(tileMode, tileModes.length - 1))];
                Shader shader = null;
                if (shaderType == 1 && colors.length > 0) {
                    shader = new LinearGradient(shaderParams[0], shaderParams[1],
                            shaderParams[2], shaderParams[3], colors,
                            positions.length == colors.length ? positions : null, tile);
                } else if (shaderType == 2 && colors.length > 0) {
                    shader = new RadialGradient(shaderParams[0], shaderParams[1],
                            shaderParams[2], colors,
                            positions.length == colors.length ? positions : null, tile);
                } else if (shaderType == 3 && bitmapPixels != null) {
                    Bitmap texture = Bitmap.createBitmap(bitmapWidth, bitmapHeight,
                            Bitmap.Config.ARGB_8888);
                    texture.setPixels(bitmapPixels, 0, bitmapWidth, 0, 0,
                            bitmapWidth, bitmapHeight);
                    Shader.TileMode tileX = tileModes[Math.max(0,
                            Math.min(tileModeX, tileModes.length - 1))];
                    Shader.TileMode tileY = tileModes[Math.max(0,
                            Math.min(tileModeY, tileModes.length - 1))];
                    BitmapShader bitmapShader = new BitmapShader(texture, tileX, tileY);
                    Matrix localMatrix = new Matrix();
                    localMatrix.setValues(new float[] {
                            bitmapMatrixValues[0], bitmapMatrixValues[2],
                            bitmapMatrixValues[4], bitmapMatrixValues[1],
                            bitmapMatrixValues[3], bitmapMatrixValues[5],
                            0f, 0f, 1f
                    });
                    bitmapShader.setLocalMatrix(localMatrix);
                    shader = bitmapShader;
                    textureToRecycle = texture;
                }
                if (shader != null && hasLocalMatrix) {
                    Matrix shaderMatrix = new Matrix();
                    shaderMatrix.setValues(new float[] {
                            localMatrixValues[0], localMatrixValues[2], localMatrixValues[4],
                            localMatrixValues[1], localMatrixValues[3], localMatrixValues[5],
                            0f, 0f, 1f
                    });
                    shader.setLocalMatrix(shaderMatrix);
                }
                if (shader != null) paint.setShader(shader);
                PorterDuff.Mode[] porterModes = PorterDuff.Mode.values();
                if (blendMode >= 0 && blendMode < porterModes.length) {
                    paint.setXfermode(new PorterDuffXfermode(porterModes[blendMode]));
                }
                if (hasColorFilter && filterMode >= 0 && filterMode < porterModes.length) {
                    paint.setColorFilter(new PorterDuffColorFilter(
                            filterColor, porterModes[filterMode]));
                }
                if (maskBlurRadius > 0f) {
                    android.graphics.BlurMaskFilter.Blur[] blurModes =
                            android.graphics.BlurMaskFilter.Blur.values();
                    paint.setMaskFilter(new android.graphics.BlurMaskFilter(
                            maskBlurRadius,
                            blurModes[Math.max(0,
                                    Math.min(maskBlurStyle, blurModes.length - 1))]));
                }
                canvas.translate(-left, -top);
                canvas.drawPath(path, paint);
                int[] pixels = new int[width * height];
                bitmap.getPixels(pixels, 0, width, 0, 0, width, height);
                if (!sLoggedRaster) {
                    sLoggedRaster = true;
                    android.util.Log.i("NestVmSkia",
                            "rasterized " + width + "x" + height);
                }
                response.writeByte(1);
                writeFloats(response, new float[0]);
                response.writeInt(left);
                response.writeInt(top);
                response.writeInt(width);
                response.writeInt(height);
                response.writeInt(pixels.length);
                for (int pixel : pixels) response.writeInt(pixel);
                paint.setShader(null);
                if (textureToRecycle != null) textureToRecycle.recycle();
                bitmap.recycle();
            } else {
                response.writeByte(0);
                writeFloats(response, new float[0]);
            }
        } catch (Throwable error) {
            android.util.Log.e("NestVmSkia", "handle failed", error);
            try {
                output.reset();
                response.writeByte(0);
                writeFloats(response, new float[0]);
            } catch (Throwable ignored) {
            }
        }
        return output.toByteArray();
    }

    private static Path decode(float[] values, int fillType) {
        Path path = new Path();
        path.setFillType(fillType == 1 ? Path.FillType.EVEN_ODD : Path.FillType.WINDING);
        int cursor = 0;
        while (cursor < values.length) {
            int verb = (int) values[cursor++];
            if (verb == 0) {
                path.moveTo(values[cursor++], values[cursor++]);
            } else if (verb == 1) {
                path.lineTo(values[cursor++], values[cursor++]);
            } else if (verb == 2) {
                path.quadTo(values[cursor++], values[cursor++],
                        values[cursor++], values[cursor++]);
            } else if (verb == 3) {
                path.cubicTo(values[cursor++], values[cursor++],
                        values[cursor++], values[cursor++],
                        values[cursor++], values[cursor++]);
            } else if (verb == 4) {
                path.close();
            } else {
                break;
            }
        }
        return path;
    }

    private static float[] encodeApproximate(Path path) {
        float[] approximate = path.approximate(0.01f);
        java.util.ArrayList<Float> result = new java.util.ArrayList<Float>();
        int cursor = 0;
        float previousFraction = -1f;
        float firstX = 0f;
        float firstY = 0f;
        float lastX = 0f;
        float lastY = 0f;
        boolean havePoint = false;
        while (cursor + 2 < approximate.length) {
            float fraction = approximate[cursor++];
            float x = approximate[cursor++];
            float y = approximate[cursor++];
            boolean newContour = !havePoint || fraction + 0.000001f < previousFraction;
            if (newContour) {
                if (havePoint && distance(firstX, firstY, lastX, lastY) < 0.05f) {
                    result.add(4f);  // CLOSE
                }
                result.add(0f);      // MOVE
                result.add(x);
                result.add(y);
                firstX = x;
                firstY = y;
            } else {
                result.add(1f);      // LINE
                result.add(x);
                result.add(y);
            }
            lastX = x;
            lastY = y;
            previousFraction = fraction;
            havePoint = true;
        }
        if (havePoint && distance(firstX, firstY, lastX, lastY) < 0.05f) {
            result.add(4f);
        }
        float[] encoded = new float[result.size()];
        for (int i = 0; i < result.size(); i++) encoded[i] = result.get(i);
        return encoded;
    }

    private static float distance(float x0, float y0, float x1, float y1) {
        float dx = x1 - x0;
        float dy = y1 - y0;
        return (float) Math.sqrt(dx * dx + dy * dy);
    }

    private static float[] readFloats(DataInputStream input) throws Exception {
        int count = input.readInt();
        if (count < 0 || count > 8_000_000) throw new IllegalArgumentException("bad array");
        float[] values = new float[count];
        for (int i = 0; i < count; i++) values[i] = input.readFloat();
        return values;
    }

    private static void writeFloats(DataOutputStream output, float[] values)
            throws Exception {
        output.writeInt(values.length);
        for (float value : values) output.writeFloat(value);
    }
}
