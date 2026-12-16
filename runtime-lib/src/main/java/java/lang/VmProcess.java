package java.lang;

import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * VM 哑进程：自研运行时无外部进程能力（Android 沙箱 + 解释器宿主），
 * {@link ProcessBuilder#start()} 返回本类实例——空输出、立即退出，
 * 调用方按"命令无输出"降级（设备信息采集链等只读 stdout）。
 */
public final class VmProcess extends Process {
    private static final InputStream EMPTY_IN = new ByteArrayInputStream(new byte[0]);

    private final OutputStream mOut = new ByteArrayOutputStream();
    private final InputStream mIn;
    private final InputStream mErr;
    private volatile boolean mDestroyed;

    public VmProcess() {
        mIn = EMPTY_IN;
        mErr = EMPTY_IN;
    }

    public VmProcess(String[] command) {
        String program = command != null && command.length > 0 && command[0] != null
                ? command[0] : "";
        String base = program.substring(program.lastIndexOf('/') + 1);
        byte[] stdout = new byte[0];
        if ("getprop".equals(base)) {
            stdout = android.os.SystemProperties.dumpAll()
                    .getBytes(java.nio.charset.StandardCharsets.UTF_8);
        } else if ("logcat".equals(base)) {
            String packageName = android.app.ActivityThread.currentPackageName();
            if (packageName == null) packageName = "";
            String line = "--------- beginning of main\n"
                    + "I ActivityManager: Start proc " + android.os.Process.myPid()
                    + ":" + packageName + "/u0a" + android.os.Process.myUid()
                    + " for " + packageName + "\n";
            stdout = line.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        } else if ("sh".equals(base)) {
            String packageName = android.app.ActivityThread.currentPackageName();
            if (packageName == null) packageName = "";
            String out = packageName + "\nuid=" + android.os.Process.myUid()
                    + " gid=" + android.os.Process.myUid() + "\n";
            stdout = out.getBytes(java.nio.charset.StandardCharsets.UTF_8);
        }
        mIn = stdout.length == 0 ? EMPTY_IN : new ByteArrayInputStream(stdout);
        mErr = EMPTY_IN;
    }

    @Override
    public OutputStream getOutputStream() {
        return mOut;
    }

    @Override
    public InputStream getInputStream() {
        return mIn;
    }

    @Override
    public InputStream getErrorStream() {
        return mErr;
    }

    @Override
    public synchronized int waitFor() {
        return 0;
    }

    @Override
    public synchronized int exitValue() {
        return 0;
    }

    @Override
    public void destroy() {
        mDestroyed = true;
    }

    @Override
    public boolean isAlive() {
        return false;
    }
}
