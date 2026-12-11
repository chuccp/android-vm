package java.util.concurrent;

import java.util.Random;

/**
 * Per-thread random generator. Thread identity and the seed/probe slots are
 * owned by the Guest Thread; the VM seam only reads and writes those slots.
 */
public final class ThreadLocalRandom extends Random {
    private static final long ADDEND = 0x9e3779b97f4a7c15L;
    private static final ThreadLocal<ThreadLocalRandom> LOCAL =
            new ThreadLocal<ThreadLocalRandom>() {
                @Override
                protected ThreadLocalRandom initialValue() {
                    return new ThreadLocalRandom();
                }
            };

    private boolean initialized;

    private ThreadLocalRandom() {
        super(0L);
        initialized = true;
    }

    public static ThreadLocalRandom current() {
        ThreadLocalRandom current = LOCAL.get();
        Thread thread = Thread.currentThread();
        long now = System.nanoTime();
        if (thread.vmGetRandomSeed() == 0L) {
            thread.vmSetRandomSeed(mix64(now ^ thread.getId()));
        }
        if (thread.vmGetRandomSecondarySeed() == 0) {
            thread.vmSetRandomSecondarySeed(mix32(now + 1L));
        }
        if (thread.vmGetRandomProbe() == 0) {
            thread.vmSetRandomProbe(mix32(now + 2L));
        }
        return current;
    }

    @Override
    public void setSeed(long seed) {
        if (initialized) {
            throw new UnsupportedOperationException("ThreadLocalRandom.setSeed");
        }
        super.setSeed(seed);
    }

    @Override
    protected int next(int bits) {
        return (int) (mix64(nextSeed()) >>> (64 - bits));
    }

    @Override
    public int nextInt() {
        return mix32(nextSeed());
    }

    @Override
    public int nextInt(int bound) {
        if (bound <= 0) throw new IllegalArgumentException("bound must be positive");
        int r = mix32(nextSeed());
        int m = bound - 1;
        if ((bound & m) == 0) {
            r &= m;
        } else {
            for (int u = r >>> 1; u + m - (r = u % bound) < 0; u = mix32(nextSeed()) >>> 1) {
            }
        }
        return r;
    }

    public int nextInt(int origin, int bound) {
        if (origin >= bound) throw new IllegalArgumentException("bound must be greater than origin");
        long range = (long) bound - (long) origin;
        if ((range & (range - 1L)) == 0L) {
            return origin + (int) (nextSeed() & (range - 1L));
        }
        long r = nextSeed() >>> 1;
        while (r + range - (r = r % range) < 0L) r = nextSeed() >>> 1;
        return origin + (int) r;
    }

    @Override
    public long nextLong() {
        return mix64(nextSeed());
    }

    public long nextLong(long bound) {
        if (bound <= 0L) throw new IllegalArgumentException("bound must be positive");
        long r = nextSeed() >>> 1;
        while (r + bound - (r = r % bound) < 0L) r = nextSeed() >>> 1;
        return r;
    }

    public long nextLong(long origin, long bound) {
        if (origin >= bound) throw new IllegalArgumentException("bound must be greater than origin");
        long range = bound - origin;
        if (range > 0L) {
            long r = nextSeed() >>> 1;
            while (r + range - (r = r % range) < 0L) r = nextSeed() >>> 1;
            return origin + r;
        }
        while (true) {
            long r = nextSeed();
            if (r >= origin && r < bound) return r;
        }
    }

    @Override
    public double nextDouble() {
        return (nextLong() >>> 11) * 0x1.0p-53;
    }

    public double nextDouble(double bound) {
        if (!(bound > 0.0)) throw new IllegalArgumentException("bound must be positive");
        double result = (nextLong() >>> 11) * 0x1.0p-53;
        result *= bound;
        return result < bound ? result : nextDown(bound);
    }

    public double nextDouble(double origin, double bound) {
        if (!(origin < bound)) {
            throw new IllegalArgumentException("bound must be greater than origin");
        }
        double result = (nextLong() >>> 11) * 0x1.0p-53;
        result = origin + result * (bound - origin);
        return result < bound ? result : nextDown(bound);
    }

    @Override
    public float nextFloat() {
        return (nextInt() >>> 8) * 0x1.0p-24f;
    }

    public float nextFloat(float bound) {
        if (!(bound > 0.0f)) throw new IllegalArgumentException("bound must be positive");
        float result = (nextInt() >>> 8) * 0x1.0p-24f;
        result *= bound;
        return result < bound ? result : nextDown(bound);
    }

    public float nextFloat(float origin, float bound) {
        if (!(origin < bound)) {
            throw new IllegalArgumentException("bound must be greater than origin");
        }
        float result = (nextInt() >>> 8) * 0x1.0p-24f;
        result = origin + result * (bound - origin);
        return result < bound ? result : nextDown(bound);
    }

    @Override
    public boolean nextBoolean() {
        return nextInt() < 0;
    }

    private long nextSeed() {
        Thread thread = Thread.currentThread();
        long seed = thread.vmGetRandomSeed() + ADDEND;
        thread.vmSetRandomSeed(seed);
        return seed;
    }

    private static long mix64(long value) {
        value = (value ^ (value >>> 30)) * 0xbf58476d1ce4e5b9L;
        value = (value ^ (value >>> 27)) * 0x94d049bb133111ebL;
        return value ^ (value >>> 31);
    }

    private static int mix32(long value) {
        value = (value ^ (value >>> 33)) * 0x62a9d9ed799705f5L;
        return (int) (((value ^ (value >>> 28)) * 0xcb24d0a5c88c35b3L) >>> 32);
    }

    private static double nextDown(double value) {
        if (Double.isNaN(value) || value == Double.NEGATIVE_INFINITY) return value;
        if (value == 0.0d) return -Double.MIN_VALUE;
        long bits = Double.doubleToRawLongBits(value);
        return Double.longBitsToDouble(bits + (value > 0.0d ? -1L : 1L));
    }

    private static float nextDown(float value) {
        if (Float.isNaN(value) || value == Float.NEGATIVE_INFINITY) return value;
        if (value == 0.0f) return -Float.MIN_VALUE;
        int bits = Float.floatToRawIntBits(value);
        return Float.intBitsToFloat(bits + (value > 0.0f ? -1 : 1));
    }
}
