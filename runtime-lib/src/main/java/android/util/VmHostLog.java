package android.util;

/**
 * 宿主 logcat 输出窄缝（唯一借用点）。
 *
 * <p>guest 的 {@link Log} 全在 lib；只有"把一行写到宿主 logcat"这个平台能力经此
 * native 借用。命名按 §1.1 的「纯宿主能力 → VmHost*」档。
 */
public final class VmHostLog {
    private VmHostLog() {
    }

    /** priority 取 android.util.Log 的 VERBOSE..ASSERT（2..7）。返回写入字符数。 */
    public static native int println(int priority, String tag, String msg);
}
