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
}
