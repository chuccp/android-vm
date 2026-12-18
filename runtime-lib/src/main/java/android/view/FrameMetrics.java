package android.view;

/**
 * Guest 侧 android.view.FrameMetrics（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class FrameMetrics {

    public static final int ANIMATION_DURATION = 2;
    public static final int COMMAND_ISSUE_DURATION = 6;
    public static final int DEADLINE = 13;
    public static final int DRAW_DURATION = 4;
    public static final int FIRST_DRAW_FRAME = 9;
    public static final int GPU_DURATION = 12;
    public static final int INPUT_HANDLING_DURATION = 1;
    public static final int INTENDED_VSYNC_TIMESTAMP = 10;
    public static final int LAYOUT_MEASURE_DURATION = 3;
    public static final int SWAP_BUFFERS_DURATION = 7;
    public static final int SYNC_DURATION = 5;
    public static final int TOTAL_DURATION = 8;
    public static final int UNKNOWN_DELAY_DURATION = 0;
    public static final int VSYNC_TIMESTAMP = 11;

    public FrameMetrics() {
    }

    public FrameMetrics(android.view.FrameMetrics a0) {
    }

    public long getMetric(int a0) {
        return 0L;
    }
}
