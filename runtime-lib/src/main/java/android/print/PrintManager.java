package android.print;

/**
 * Guest 侧 android.print.PrintManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class PrintManager {

    public PrintManager() {
    }

    public java.util.List getPrintJobs() {
        return null;
    }

    public android.print.PrintJob print(java.lang.String a0, android.print.PrintDocumentAdapter a1, android.print.PrintAttributes a2) {
        return null;
    }

    public boolean isPrintServiceEnabled(android.content.ComponentName a0) {
        return false;
    }
}
