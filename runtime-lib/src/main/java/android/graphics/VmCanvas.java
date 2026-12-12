package android.graphics;

/**
 * Canvas 的 HOST 后端窄门面（C11 / VMH-017）。
 *
 * <p>职责边界：{@link Canvas} 持有树/矩阵栈/裁剪等语义状态，本类只表示"把绘制指令
 * 交给宿主执行"这一后端选择点。当前唯一实现是 HOST（宿主 Canvas 光栅/GPU 提交，
 * 由 {@link Canvas} 的 native 方法把指令转交给 C++ 侧的 Canvas 实现）。
 *
 * <p>HEADLESS 后端（A 记录/丢弃、B 指令流、C 软件光栅）按文档 §9.6 尚未定案，
 * 定案前不落地实现，也不允许用"假像素"冒充渲染结果。
 */
public final class VmCanvas {
    private VmCanvas() {
    }

    /** 当前后端标识；HEADLESS 未定案前恒为 HOST。 */
    public static final String BACKEND_HOST = "host";

    public static String backend() {
        return BACKEND_HOST;
    }
}
