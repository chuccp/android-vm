package android.media;

import java.util.concurrent.Executor;

/**
 * Guest 侧 android.media.Spatializer（API 32+，AOSP 最小语义面）。
 *
 * <p>本 VM 无空间音频硬件/服务（无真实 audio spatializer），按 AOSP
 * “设备不支持空间音频”形态投影：对象存在、@ImmersiveAudioLevel==NONE、
 * isAvailable()/isEnabled()==false、监听注册为空操作；不伪造音频能力。
 */
public final class Spatializer {
    public static final int SPATIALIZER_IMMERSIVE_LEVEL_NONE = 0;
    public static final int SPATIALIZER_IMMERSIVE_LEVEL_MULTICHANNEL = 1;
    public static final int SPATIALIZER_IMMERSIVE_LEVEL_IMMERSIVE = 2;

    public interface OnSpatializerStateChangedListener {
        void onSpatializerAvailableChanged(Spatializer spatializer, boolean available);
        void onSpatializerEnabledChanged(Spatializer spatializer, boolean enabled);
    }

    public Spatializer() {}

    public int getImmersiveAudioLevel() {
        return SPATIALIZER_IMMERSIVE_LEVEL_NONE;
    }

    public boolean isAvailable() {
        return false;
    }

    public boolean isEnabled() {
        return false;
    }

    public void setEnabled(boolean enabled) {}

    public boolean canBeSpatialized(AudioAttributes attributes, AudioFormat format) {
        return false;
    }

    public void addOnSpatializerStateChangedListener(
            Executor executor, OnSpatializerStateChangedListener listener) {}

    public void removeOnSpatializerStateChangedListener(
            OnSpatializerStateChangedListener listener) {}
}
