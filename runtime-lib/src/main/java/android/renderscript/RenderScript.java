package android.renderscript;

/**
 * Guest 侧 android.renderscript.RenderScript（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class RenderScript {

    public static final int CREATE_FLAG_LOW_LATENCY = 2;
    public static final int CREATE_FLAG_LOW_POWER = 4;
    public static final int CREATE_FLAG_NONE = 0;

    public RenderScript() {
    }

    public static long getMinorVersion() {
        return 0L;
    }

    public void setMessageHandler(android.renderscript.RenderScript.RSMessageHandler a0) {
    }

    public android.renderscript.RenderScript.RSMessageHandler getMessageHandler() {
        return null;
    }

    public void sendMessage(int a0, int[] a1) {
    }

    public void setErrorHandler(android.renderscript.RenderScript.RSErrorHandler a0) {
    }

    public android.renderscript.RenderScript.RSErrorHandler getErrorHandler() {
        return null;
    }

    public void setPriority(android.renderscript.RenderScript.Priority a0) {
    }

    public android.content.Context getApplicationContext() {
        return null;
    }

    public static android.renderscript.RenderScript create(android.content.Context a0) {
        return null;
    }

    public static android.renderscript.RenderScript create(android.content.Context a0, android.renderscript.RenderScript.ContextType a1) {
        return null;
    }

    public static android.renderscript.RenderScript create(android.content.Context a0, android.renderscript.RenderScript.ContextType a1, int a2) {
        return null;
    }

    public static void releaseAllContexts() {
    }

    public static android.renderscript.RenderScript createMultiContext(android.content.Context a0, android.renderscript.RenderScript.ContextType a1, int a2, int a3) {
        return null;
    }

    public void contextDump() {
    }

    public void finish() {
    }

    public void finalize() {
    }

    public void destroy() {
    }

    public enum ContextType {

        NORMAL, DEBUG, PROFILE;


    }

    public enum Priority {

        LOW, NORMAL;


    }

    public class RSErrorHandler implements java.lang.Runnable {

        public java.lang.String mErrorMessage = null;
        public int mErrorNum = 0;

        public RSErrorHandler() {
        }

        public void run() {
        }
    }

    public class RSMessageHandler implements java.lang.Runnable {

        public int[] mData = null;
        public int mID = 0;
        public int mLength = 0;

        public RSMessageHandler() {
        }

        public void run() {
        }
    }
}
