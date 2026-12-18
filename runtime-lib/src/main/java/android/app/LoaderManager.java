package android.app;

/**
 * Guest 侧 android.app.LoaderManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class LoaderManager {

    public LoaderManager() {
    }

    public android.content.Loader initLoader(int a0, android.os.Bundle a1, android.app.LoaderManager.LoaderCallbacks a2) {
        return null;
    }

    public android.content.Loader restartLoader(int a0, android.os.Bundle a1, android.app.LoaderManager.LoaderCallbacks a2) {
        return null;
    }

    public void destroyLoader(int a0) {
    }

    public android.content.Loader getLoader(int a0) {
        return null;
    }

    public void dump(java.lang.String a0, java.io.FileDescriptor a1, java.io.PrintWriter a2, java.lang.String[] a3) {
    }

    public static void enableDebugLogging(boolean a0) {
    }

    public interface LoaderCallbacks<D> {

        default android.content.Loader onCreateLoader(int a0, android.os.Bundle a1) {
            return null;
        }

        default void onLoadFinished(android.content.Loader a0, java.lang.Object a1) {
        }

        default void onLoaderReset(android.content.Loader a0) {
        }
    }
}
