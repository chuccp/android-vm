package android.view;

/**
 * Guest 侧 android.view.PixelCopy（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PixelCopy {

    public static final int ERROR_DESTINATION_INVALID = 5;
    public static final int ERROR_SOURCE_INVALID = 4;
    public static final int ERROR_SOURCE_NO_DATA = 3;
    public static final int ERROR_TIMEOUT = 2;
    public static final int ERROR_UNKNOWN = 1;
    public static final int SUCCESS = 0;

    public PixelCopy() {
    }

    public static void request(android.view.SurfaceView a0, android.graphics.Bitmap a1, android.view.PixelCopy.OnPixelCopyFinishedListener a2, android.os.Handler a3) {
    }

    public static void request(android.view.SurfaceView a0, android.graphics.Rect a1, android.graphics.Bitmap a2, android.view.PixelCopy.OnPixelCopyFinishedListener a3, android.os.Handler a4) {
    }

    public static void request(android.view.Surface a0, android.graphics.Bitmap a1, android.view.PixelCopy.OnPixelCopyFinishedListener a2, android.os.Handler a3) {
    }

    public static void request(android.view.Surface a0, android.graphics.Rect a1, android.graphics.Bitmap a2, android.view.PixelCopy.OnPixelCopyFinishedListener a3, android.os.Handler a4) {
    }

    public static void request(android.view.Window a0, android.graphics.Bitmap a1, android.view.PixelCopy.OnPixelCopyFinishedListener a2, android.os.Handler a3) {
    }

    public static void request(android.view.Window a0, android.graphics.Rect a1, android.graphics.Bitmap a2, android.view.PixelCopy.OnPixelCopyFinishedListener a3, android.os.Handler a4) {
    }

    public static void request(android.view.PixelCopy.Request a0, java.util.concurrent.Executor a1, java.util.function.Consumer a2) {
    }

    public interface OnPixelCopyFinishedListener {

        default void onPixelCopyFinished(int a0) {
        }
    }

    public final class Request {

        public Request() {
        }

        public android.graphics.Bitmap getDestinationBitmap() {
            return null;
        }

        public android.graphics.Rect getSourceRect() {
            return null;
        }

        public final class Builder {

            public Builder() {
            }

            public static android.view.PixelCopy.Request.Builder ofWindow(android.view.Window a0) {
                return null;
            }

            public static android.view.PixelCopy.Request.Builder ofWindow(android.view.View a0) {
                return null;
            }

            public static android.view.PixelCopy.Request.Builder ofSurface(android.view.Surface a0) {
                return null;
            }

            public static android.view.PixelCopy.Request.Builder ofSurface(android.view.SurfaceView a0) {
                return null;
            }

            public android.view.PixelCopy.Request.Builder setSourceRect(android.graphics.Rect a0) {
                return null;
            }

            public android.view.PixelCopy.Request.Builder setDestinationBitmap(android.graphics.Bitmap a0) {
                return null;
            }

            public android.view.PixelCopy.Request build() {
                return null;
            }
        }
    }

    public final class Result {

        public Result() {
        }

        public int getStatus() {
            return 0;
        }

        public android.graphics.Bitmap getBitmap() {
            return null;
        }
    }
}
