package android.graphics;

/**
 * Guest 侧 android.graphics.RecordingCanvas（AOSP 公开面补齐）。
 *
 * <p>语义：RecordingCanvas 继承 Canvas 的全部绘制/变换/裁剪方法，底层 native
 * Canvas 由 RenderNode.beginRecording() 绑定为录制显示列表；不再把 draw* 覆写为
 * 空实现（那会吞掉 Compose/自定义绘制命令）。
 */
public final class RecordingCanvas extends Canvas {

    public RecordingCanvas() {
        super();
    }

    public void setDensity(int density) {
        // 屏幕密度由资源系统统一管理，画布录制不依赖该设置。
    }

    public boolean isHardwareAccelerated() {
        return true;
    }

    public boolean isOpaque() {
        return false;
    }

    public int getMaximumBitmapWidth() {
        return 4096;
    }

    public int getMaximumBitmapHeight() {
        return 4096;
    }

    public void enableZ() {
        // Z 排序由宿主合成顺序承担。
    }

    public void disableZ() {
    }
}