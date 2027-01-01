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

    /** AOSP 同形：VmPolicy 是静态嵌套类，默认策略为 LAX。 */
    public static final class VmPolicy {
        public static final VmPolicy LAX = new VmPolicy();

        private VmPolicy() {
        }

        @Override
        public String toString() {
            return "VmPolicy(LAX)";
        }

        public static final class Builder {
            private VmPolicy policy = LAX;

            public Builder() {
            }

            public Builder(VmPolicy policy) {
                this.policy = policy == null ? LAX : policy;
            }

            public Builder setClassInstanceLimit(Class<?> klass, int instanceLimit) {
                return this;
            }

            public Builder detectActivityLeaks() { return this; }
            public Builder detectNonSdkApiUsage() { return this; }
            public Builder permitNonSdkApiUsage() { return this; }
            public Builder detectAll() { return this; }
            public Builder detectLeakedSqlLiteObjects() { return this; }
            public Builder detectLeakedClosableObjects() { return this; }
            public Builder detectLeakedRegistrationObjects() { return this; }
            public Builder detectFileUriExposure() { return this; }
            public Builder detectCleartextNetwork() { return this; }
            public Builder detectContentUriWithoutPermission() { return this; }
            public Builder detectUntaggedSockets() { return this; }
            public Builder detectImplicitDirectBoot() { return this; }
            public Builder detectCredentialProtectedWhileLocked() { return this; }
            public Builder detectIncorrectContextUse() { return this; }
            public Builder detectUnsafeIntentLaunch() { return this; }
            public Builder permitUnsafeIntentLaunch() { return this; }
            public Builder penaltyDeath() { return this; }
            public Builder penaltyDeathOnCleartextNetwork() { return this; }
            public Builder penaltyDeathOnFileUriExposure() { return this; }
            public Builder penaltyLog() { return this; }
            public Builder penaltyDropBox() { return this; }
            public Builder penaltyListener(java.util.concurrent.Executor executor,
                                           OnVmViolationListener listener) {
                return this;
            }

            public VmPolicy build() {
                return policy;
            }
        }
    }

    private static VmPolicy sVmPolicy = VmPolicy.LAX;

    public static VmPolicy getVmPolicy() {
        return sVmPolicy;
    }

    public static void setVmPolicy(VmPolicy policy) {
        sVmPolicy = policy == null ? VmPolicy.LAX : policy;
    }
}
