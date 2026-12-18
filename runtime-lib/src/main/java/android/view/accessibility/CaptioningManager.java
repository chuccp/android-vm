package android.view.accessibility;

/**
 * Guest 侧 android.view.accessibility.CaptioningManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class CaptioningManager {

    public CaptioningManager() {
    }

    public boolean isEnabled() {
        return false;
    }

    public java.util.Locale getLocale() {
        return null;
    }

    public float getFontScale() {
        return 0.0f;
    }

    public android.view.accessibility.CaptioningManager.CaptionStyle getUserStyle() {
        return null;
    }

    public boolean isSystemAudioCaptioningEnabled() {
        return false;
    }

    public boolean isSystemAudioCaptioningUiEnabled() {
        return false;
    }

    public void addCaptioningChangeListener(android.view.accessibility.CaptioningManager.CaptioningChangeListener a0) {
    }

    public void removeCaptioningChangeListener(android.view.accessibility.CaptioningManager.CaptioningChangeListener a0) {
    }

    public boolean isCallCaptioningEnabled() {
        return false;
    }

    public final class CaptionStyle {

        public static final int EDGE_TYPE_DEPRESSED = 4;
        public static final int EDGE_TYPE_DROP_SHADOW = 2;
        public static final int EDGE_TYPE_NONE = 0;
        public static final int EDGE_TYPE_OUTLINE = 1;
        public static final int EDGE_TYPE_RAISED = 3;
        public static final int EDGE_TYPE_UNSPECIFIED = -1;
        public int backgroundColor = 0;
        public int edgeColor = 0;
        public int edgeType = 0;
        public int foregroundColor = 0;
        public int windowColor = 0;

        public CaptionStyle() {
        }

        public boolean hasBackgroundColor() {
            return false;
        }

        public boolean hasForegroundColor() {
            return false;
        }

        public boolean hasEdgeType() {
            return false;
        }

        public boolean hasEdgeColor() {
            return false;
        }

        public boolean hasWindowColor() {
            return false;
        }

        public android.graphics.Typeface getTypeface() {
            return null;
        }
    }

    public class CaptioningChangeListener {

        public CaptioningChangeListener() {
        }

        public void onEnabledChanged(boolean a0) {
        }

        public void onUserStyleChanged(android.view.accessibility.CaptioningManager.CaptionStyle a0) {
        }

        public void onLocaleChanged(java.util.Locale a0) {
        }

        public void onFontScaleChanged(float a0) {
        }

        public void onSystemAudioCaptioningChanged(boolean a0) {
        }

        public void onSystemAudioCaptioningUiChanged(boolean a0) {
        }
    }
}
