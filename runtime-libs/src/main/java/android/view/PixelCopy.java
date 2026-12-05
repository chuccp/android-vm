package android.view;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Rect;
import android.os.Handler;

import java.util.concurrent.Executor;
import java.util.function.Consumer;

/** Copies pixels from guest surfaces or window content into a destination bitmap. */
public final class PixelCopy {
    public static final int SUCCESS = 0;
    public static final int ERROR_UNKNOWN = 1;
    public static final int ERROR_TIMEOUT = 2;
    public static final int ERROR_SOURCE_NO_DATA = 3;
    public static final int ERROR_SOURCE_INVALID = 4;
    public static final int ERROR_DESTINATION_INVALID = 5;

    public interface OnPixelCopyFinishedListener {
        void onPixelCopyFinished(int copyResult);
    }

    private PixelCopy() { }

    public static void request(SurfaceView source, Bitmap dest,
                               OnPixelCopyFinishedListener listener, Handler handler) {
        request(source, null, dest, listener, handler);
    }
    public static void request(SurfaceView source, Rect sourceRect, Bitmap dest,
                               OnPixelCopyFinishedListener listener, Handler handler) {
        int status = source == null ? ERROR_SOURCE_INVALID
                : copySurface(source.getHolder().getSurface(), sourceRect, dest);
        dispatch(status, listener, handler);
    }
    public static void request(Surface source, Bitmap dest,
                               OnPixelCopyFinishedListener listener, Handler handler) {
        request(source, null, dest, listener, handler);
    }
    public static void request(Surface source, Rect sourceRect, Bitmap dest,
                               OnPixelCopyFinishedListener listener, Handler handler) {
        dispatch(copySurface(source, sourceRect, dest), listener, handler);
    }
    public static void request(Window source, Bitmap dest,
                               OnPixelCopyFinishedListener listener, Handler handler) {
        request(source, null, dest, listener, handler);
    }
    public static void request(Window source, Rect sourceRect, Bitmap dest,
                               OnPixelCopyFinishedListener listener, Handler handler) {
        int status = source == null ? ERROR_SOURCE_INVALID
                : copySurface(findSurface(source.getContentViewForVm()), sourceRect, dest);
        dispatch(status, listener, handler);
    }

    public static void request(Request request, Executor callbackExecutor,
                               Consumer<Result> callback) {
        if (request == null) throw new NullPointerException("request");
        if (callbackExecutor == null) throw new NullPointerException("callbackExecutor");
        if (callback == null) throw new NullPointerException("callback");
        final int status = request.copy();
        final Result result = new Result(status, status == SUCCESS
                ? request.destinationBitmap : null);
        callbackExecutor.execute(new Runnable() {
            @Override public void run() { callback.accept(result); }
        });
    }

    private static int copySurface(Surface surface, Rect sourceRect, Bitmap dest) {
        if (dest == null) return ERROR_DESTINATION_INVALID;
        if (dest.isRecycled()) return ERROR_DESTINATION_INVALID;
        if (surface == null || !surface.isValid()) return ERROR_SOURCE_INVALID;
        Bitmap source = surface.getBitmap();
        if (source == null || source.isRecycled()) return ERROR_SOURCE_NO_DATA;
        Rect src = sourceRect == null
                ? new Rect(0, 0, source.getWidth(), source.getHeight())
                : new Rect(sourceRect);
        if (src.isEmpty() || src.left < 0 || src.top < 0
                || src.right > source.getWidth() || src.bottom > source.getHeight()) {
            return ERROR_SOURCE_INVALID;
        }
        Rect dst = new Rect(0, 0, Math.min(dest.getWidth(), src.width()),
                Math.min(dest.getHeight(), src.height()));
        if (dst.isEmpty()) return ERROR_DESTINATION_INVALID;
        new Canvas(dest).drawBitmap(source, src, dst, null);
        return SUCCESS;
    }

    private static Surface findSurface(View view) {
        if (view instanceof SurfaceView) return ((SurfaceView) view).getHolder().getSurface();
        if (!(view instanceof ViewGroup)) return null;
        ViewGroup group = (ViewGroup) view;
        for (int i = 0; i < group.getChildCount(); i++) {
            Surface surface = findSurface(group.getChildAt(i));
            if (surface != null && surface.isValid()) return surface;
        }
        return null;
    }

    private static void dispatch(int status, OnPixelCopyFinishedListener listener,
                                 Handler handler) {
        if (listener == null) return;
        if (handler == null) {
            listener.onPixelCopyFinished(status);
        } else {
            handler.post(new Runnable() {
                @Override public void run() { listener.onPixelCopyFinished(status); }
            });
        }
    }

    public static final class Result {
        private final int status;
        private final Bitmap bitmap;
        private Result(int status, Bitmap bitmap) {
            this.status = status;
            this.bitmap = bitmap;
        }
        public int getStatus() { return status; }
        public Bitmap getBitmap() { return bitmap; }
    }

    public static final class Request {
        private final Surface surface;
        private final Window window;
        private final View view;
        private final Bitmap destinationBitmap;
        private final Rect sourceRect;

        private Request(Surface surface, Window window, View view, Bitmap bitmap, Rect rect) {
            this.surface = surface;
            this.window = window;
            this.view = view;
            this.destinationBitmap = bitmap;
            this.sourceRect = rect;
        }
        public Bitmap getDestinationBitmap() { return destinationBitmap; }
        public Rect getSourceRect() { return sourceRect == null ? null : new Rect(sourceRect); }
        int copy() {
            Surface source = surface;
            if (source == null && view instanceof SurfaceView) {
                source = ((SurfaceView) view).getHolder().getSurface();
            }
            if (source == null && window != null) {
                source = findSurface(window.getContentViewForVm());
            }
            return copySurface(source, sourceRect, destinationBitmap);
        }

        public static final class Builder {
            private Surface surface;
            private Window window;
            private View view;
            private Bitmap bitmap;
            private Rect sourceRect;

            public static Builder ofSurface(Surface value) {
                Builder builder = new Builder();
                if (value == null) throw new NullPointerException("source");
                builder.surface = value;
                return builder;
            }
            public static Builder ofSurface(SurfaceView value) {
                Builder builder = new Builder();
                if (value == null) throw new NullPointerException("source");
                builder.view = value;
                return builder;
            }
            public static Builder ofWindow(Window value) {
                Builder builder = new Builder();
                if (value == null) throw new NullPointerException("source");
                builder.window = value;
                return builder;
            }
            public static Builder ofWindow(View value) {
                Builder builder = new Builder();
                if (value == null) throw new NullPointerException("source");
                builder.view = value;
                return builder;
            }
            public Builder setDestinationBitmap(Bitmap value) {
                if (value == null) throw new NullPointerException("destinationBitmap");
                bitmap = value;
                return this;
            }
            public Builder setSourceRect(Rect value) {
                sourceRect = value == null ? null : new Rect(value);
                return this;
            }
            public Request build() {
                if (bitmap == null) throw new IllegalStateException("Destination bitmap not set");
                return new Request(surface, window, view, bitmap, sourceRect);
            }
        }
    }
}
