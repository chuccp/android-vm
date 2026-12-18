package android.accessibilityservice;

/**
 * Guest 侧 android.accessibilityservice.GestureDescription（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class GestureDescription {

    public GestureDescription() {
    }

    public static int getMaxStrokeCount() {
        return 0;
    }

    public static long getMaxGestureDuration() {
        return 0L;
    }

    public int getStrokeCount() {
        return 0;
    }

    public android.accessibilityservice.GestureDescription.StrokeDescription getStroke(int a0) {
        return null;
    }

    public int getDisplayId() {
        return 0;
    }

    public class Builder {

        public Builder() {
        }

        public android.accessibilityservice.GestureDescription.Builder addStroke(android.accessibilityservice.GestureDescription.StrokeDescription a0) {
            return null;
        }

        public android.accessibilityservice.GestureDescription.Builder setDisplayId(int a0) {
            return null;
        }

        public android.accessibilityservice.GestureDescription build() {
            return null;
        }
    }

    public class StrokeDescription {

        public StrokeDescription() {
        }

        public StrokeDescription(android.graphics.Path a0, long a1, long a2) {
        }

        public StrokeDescription(android.graphics.Path a0, long a1, long a2, boolean a3) {
        }

        public android.graphics.Path getPath() {
            return null;
        }

        public long getStartTime() {
            return 0L;
        }

        public long getDuration() {
            return 0L;
        }

        public android.accessibilityservice.GestureDescription.StrokeDescription continueStroke(android.graphics.Path a0, long a1, long a2, boolean a3) {
            return null;
        }

        public boolean willContinue() {
            return false;
        }
    }
}
