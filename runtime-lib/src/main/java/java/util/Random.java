package java.util;

/**
 * Guest 侧 java.util.Random（lib owner）。
 *
 * <p>按 AOSP/OpenJDK 的 48 位线性同余生成器实现：seed = (seed * 0x5DEECE66D + 0xB)
 * &amp; ((1 &lt;&lt; 48) - 1)，next(bits) 取高 bits 位。无参构造器用进程内单调种子序列，
 * 不依赖时钟（VM 侧时钟接口尚未在本类可用范围内）。
 */
public class Random {

    private static final long MULTIPLIER = 0x5DEECE66DL;
    private static final long ADDEND = 0xBL;
    private static final long MASK = (1L << 48) - 1;

    private static long seedCounter;

    private long seed;

    public Random() {
        this(nextInitialSeed());
    }

    public Random(long seed) {
        setSeed(seed);
    }

    private static long nextInitialSeed() {
        seedCounter = seedCounter * 6364136223846793005L + 1442695040888963407L;
        return seedCounter;
    }

    public void setSeed(long value) {
        seed = (value ^ MULTIPLIER) & MASK;
    }

    protected int next(int bits) {
        seed = (seed * MULTIPLIER + ADDEND) & MASK;
        return (int) (seed >>> (48 - bits));
    }

    public int nextInt() {
        return next(32);
    }

    public int nextInt(int bound) {
        if (bound <= 0) throw new IllegalArgumentException("bound must be positive");
        if ((bound & -bound) == bound) {
            return (int) ((bound * (long) next(31)) >> 31);
        }
        int bits;
        int value;
        do {
            bits = next(31);
            value = bits % bound;
        } while (bits - value + (bound - 1) < 0);
        return value;
    }

    public long nextLong() {
        return ((long) next(32) << 32) + next(32);
    }

    public boolean nextBoolean() {
        return next(1) != 0;
    }

    public float nextFloat() {
        return next(24) / ((float) (1 << 24));
    }

    public double nextDouble() {
        return (((long) next(26) << 27) + next(27)) / (double) (1L << 53);
    }

    public void nextBytes(byte[] bytes) {
        if (bytes == null) return;
        int index = 0;
        while (index < bytes.length) {
            int random = nextInt();
            int remaining = bytes.length - index;
            int chunk = remaining < 4 ? remaining : 4;
            while (chunk-- > 0) {
                bytes[index++] = (byte) random;
                random >>= 8;
            }
        }
    }
}
