package android.os;

/**
 * Guest 侧 android.os.AsyncTask（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class AsyncTask<Params, Progress, Result> {

    public static final java.util.concurrent.Executor SERIAL_EXECUTOR = null;
    public static final java.util.concurrent.Executor THREAD_POOL_EXECUTOR = null;

    public AsyncTask() {
    }

    public android.os.AsyncTask.Status getStatus() {
        return null;
    }

    public java.lang.Object doInBackground(java.lang.Object[] a0) {
        return null;
    }

    public void onPreExecute() {
    }

    public void onPostExecute(java.lang.Object a0) {
    }

    public void onProgressUpdate(java.lang.Object[] a0) {
    }

    public void onCancelled(java.lang.Object a0) {
    }

    public void onCancelled() {
    }

    public boolean isCancelled() {
        return false;
    }

    public boolean cancel(boolean a0) {
        return false;
    }

    public java.lang.Object get() {
        return null;
    }

    public java.lang.Object get(long a0, java.util.concurrent.TimeUnit a1) {
        return null;
    }

    public android.os.AsyncTask execute(java.lang.Object[] a0) {
        return null;
    }

    public android.os.AsyncTask executeOnExecutor(java.util.concurrent.Executor a0, java.lang.Object[] a1) {
        return null;
    }

    public static void execute(java.lang.Runnable a0) {
    }

    public void publishProgress(java.lang.Object[] a0) {
    }

    public enum Status {

        PENDING, RUNNING, FINISHED;


    }
}
