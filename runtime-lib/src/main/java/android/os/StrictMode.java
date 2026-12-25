package android.os;

/**
 * Minimal AOSP android.os.StrictMode projection. The VM does not diagnose
 * disk/network access, so policies are inert configuration objects.
 */
public class StrictMode {

    public static class ThreadPolicy {
        private ThreadPolicy() {
        }

        public static class Builder {
            public Builder() {
            }

            public Builder(ThreadPolicy policy) {
            }

            public Builder detectNetwork() {
                return this;
            }

            public Builder detectDiskReads() {
                return this;
            }

            public Builder detectDiskWrites() {
                return this;
            }

            public Builder detectAll() {
                return this;
            }

            public Builder penaltyLog() {
                return this;
            }

            public Builder penaltyDeath() {
                return this;
            }

            public Builder permitUnbufferedIo() {
                return this;
            }

            public Builder permitNetwork() {
                return this;
            }

            public Builder permitDiskReads() {
                return this;
            }

            public Builder permitDiskWrites() {
                return this;
            }

            public Builder permitAll() {
                return this;
            }

            public ThreadPolicy build() {
                return DEFAULT;
            }
        }
    }

    private static final ThreadPolicy DEFAULT = new ThreadPolicy();

    public StrictMode() {
    }

    public static ThreadPolicy getThreadPolicy() {
        return DEFAULT;
    }

    public static void setThreadPolicy(ThreadPolicy policy) {
    }

    public static ThreadPolicy allowThreadDiskReads() {
        return DEFAULT;
    }

    public static ThreadPolicy allowThreadDiskWrites() {
        return DEFAULT;
    }

    public interface OnVmViolationListener {


        default void onVmViolation(android.os.strictmode.Violation a0) {
        }
    }

    public final class VmPolicy {

        public static final android.os.StrictMode.VmPolicy LAX = null;

        public VmPolicy() {
        }

        public java.lang.String toString() {
            return null;
        }

        public final class Builder {


            public Builder() {
            }

            public Builder(android.os.StrictMode.VmPolicy a0) {
            }

            public android.os.StrictMode.VmPolicy.Builder setClassInstanceLimit(java.lang.Class a0, int a1) {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectActivityLeaks() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectNonSdkApiUsage() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder permitNonSdkApiUsage() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectAll() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectLeakedSqlLiteObjects() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectLeakedClosableObjects() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectLeakedRegistrationObjects() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectFileUriExposure() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectCleartextNetwork() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectContentUriWithoutPermission() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectUntaggedSockets() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectImplicitDirectBoot() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectCredentialProtectedWhileLocked() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectIncorrectContextUse() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder detectUnsafeIntentLaunch() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder permitUnsafeIntentLaunch() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder penaltyDeath() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder penaltyDeathOnCleartextNetwork() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder penaltyDeathOnFileUriExposure() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder penaltyLog() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder penaltyDropBox() {
                return null;
            }

            public android.os.StrictMode.VmPolicy.Builder penaltyListener(java.util.concurrent.Executor a0, android.os.StrictMode.OnVmViolationListener a1) {
                return null;
            }

            public android.os.StrictMode.VmPolicy build() {
                return null;
            }
        }
    }
}
