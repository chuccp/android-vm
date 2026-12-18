package android.webkit;

/**
 * Guest 侧 android.webkit.PermissionRequest（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class PermissionRequest {

    public static final java.lang.String RESOURCE_AUDIO_CAPTURE = "android.webkit.resource.AUDIO_CAPTURE";
    public static final java.lang.String RESOURCE_MIDI_SYSEX = "android.webkit.resource.MIDI_SYSEX";
    public static final java.lang.String RESOURCE_PROTECTED_MEDIA_ID = "android.webkit.resource.PROTECTED_MEDIA_ID";
    public static final java.lang.String RESOURCE_VIDEO_CAPTURE = "android.webkit.resource.VIDEO_CAPTURE";

    public PermissionRequest() {
    }

    public android.net.Uri getOrigin() {
        return null;
    }

    public java.lang.String[] getResources() {
        return null;
    }

    public void grant(java.lang.String[] a0) {
    }

    public void deny() {
    }
}
