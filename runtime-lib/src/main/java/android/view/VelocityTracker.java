package android.view;

/**
 * Guest-side android.view.VelocityTracker.
 *
 * <p>Keeps a short sample history per pointer (including batched MotionEvent
 * historical samples) and estimates the velocity with a least-squares fit over
 * the last 100 ms, matching the horizon and stability of AOSP's native
 * VelocityTracker strategy. A naive last-two-samples delta is extremely
 * sensitive to one jittery touch sample and produced erratic fling speeds for
 * RecyclerView / ViewPager2 / DrawerLayout drags.
 */
public final class VelocityTracker {

    private static final int MAX_POINTERS = 8;
    private static final int HISTORY_SIZE = 20;
    private static final long HORIZON_MS = 100L;

    private final int[] pointerIds = new int[MAX_POINTERS];
    private final long[][] sampleTimes = new long[MAX_POINTERS][HISTORY_SIZE];
    private final float[][] sampleX = new float[MAX_POINTERS][HISTORY_SIZE];
    private final float[][] sampleY = new float[MAX_POINTERS][HISTORY_SIZE];
    private final int[] sampleCount = new int[MAX_POINTERS];
    private final float[] pointerXVelocity = new float[MAX_POINTERS];
    private final float[] pointerYVelocity = new float[MAX_POINTERS];
    private int pointerCount;

    private float xVelocity;
    private float yVelocity;

    private VelocityTracker() {
    }

    public static VelocityTracker obtain() {
        return new VelocityTracker();
    }

    public void addMovement(MotionEvent event) {
        if (event == null) return;
        final int pointers = Math.min(event.getPointerCount(), MAX_POINTERS);
        final int history = event.getHistorySize();
        for (int i = 0; i < pointers; i++) {
            final int id = event.getPointerId(i);
            int slot = indexOf(id);
            if (slot < 0) {
                if (pointerCount >= MAX_POINTERS) continue;
                slot = pointerCount++;
                pointerIds[slot] = id;
                sampleCount[slot] = 0;
            }
            for (int h = 0; h < history; h++) {
                addSample(slot, event.getHistoricalEventTime(h),
                        event.getHistoricalX(i, h), event.getHistoricalY(i, h));
            }
            addSample(slot, event.getEventTime(), event.getX(i), event.getY(i));
        }
    }

    private void addSample(int slot, long timeMs, float x, float y) {
        final int count = sampleCount[slot];
        if (count > 0 && timeMs == sampleTimes[slot][count - 1]) {
            // Same timestamp: replace the newest sample, matching the native
            // tracker's pointer-position update semantics.
            sampleX[slot][count - 1] = x;
            sampleY[slot][count - 1] = y;
            return;
        }
        if (count < HISTORY_SIZE) {
            sampleTimes[slot][count] = timeMs;
            sampleX[slot][count] = x;
            sampleY[slot][count] = y;
            sampleCount[slot] = count + 1;
        } else {
            System.arraycopy(sampleTimes[slot], 1, sampleTimes[slot], 0, HISTORY_SIZE - 1);
            System.arraycopy(sampleX[slot], 1, sampleX[slot], 0, HISTORY_SIZE - 1);
            System.arraycopy(sampleY[slot], 1, sampleY[slot], 0, HISTORY_SIZE - 1);
            sampleTimes[slot][HISTORY_SIZE - 1] = timeMs;
            sampleX[slot][HISTORY_SIZE - 1] = x;
            sampleY[slot][HISTORY_SIZE - 1] = y;
        }
    }

    public void computeCurrentVelocity(int units) {
        computeCurrentVelocity(units, Float.MAX_VALUE);
    }

    public void computeCurrentVelocity(int units, float maxVelocity) {
        final float scale = units;
        int last = pointerCount - 1;
        for (int slot = 0; slot < pointerCount; slot++) {
            final int count = sampleCount[slot];
            pointerXVelocity[slot] = clamp(
                    estimateVelocity(sampleTimes[slot], sampleX[slot], count) * scale,
                    maxVelocity);
            pointerYVelocity[slot] = clamp(
                    estimateVelocity(sampleTimes[slot], sampleY[slot], count) * scale,
                    maxVelocity);
        }
        if (last >= 0) {
            xVelocity = pointerXVelocity[last];
            yVelocity = pointerYVelocity[last];
        } else {
            xVelocity = 0f;
            yVelocity = 0f;
        }
    }

    private static float estimateVelocity(long[] times, float[] values, int count) {
        if (count < 2) return 0f;
        final long newest = times[count - 1];
        final long oldest = newest - HORIZON_MS;
        float sumT = 0f;
        float sumV = 0f;
        float sumTT = 0f;
        float sumTV = 0f;
        int n = 0;
        for (int i = count - 1; i >= 0; i--) {
            if (times[i] < oldest) break;
            final float t = (float) (times[i] - newest);
            final float v = values[i];
            sumT += t;
            sumV += v;
            sumTT += t * t;
            sumTV += t * v;
            n++;
        }
        final float denom = n * sumTT - sumT * sumT;
        if (n >= 2 && denom > 0.001f) {
            return (n * sumTV - sumT * sumV) / denom;
        }
        final int prev = count - 2;
        final long dt = times[count - 1] - times[prev];
        if (dt <= 0L) return 0f;
        return (values[count - 1] - values[prev]) / (float) dt;
    }

    private static float clamp(float value, float maxMagnitude) {
        if (value > maxMagnitude) return maxMagnitude;
        if (value < -maxMagnitude) return -maxMagnitude;
        return value;
    }

    public float getXVelocity() {
        return xVelocity;
    }

    public float getYVelocity() {
        return yVelocity;
    }

    public float getXVelocity(int id) {
        int slot = indexOf(id);
        return slot < 0 ? 0f : pointerXVelocity[slot];
    }

    public float getYVelocity(int id) {
        int slot = indexOf(id);
        return slot < 0 ? 0f : pointerYVelocity[slot];
    }

    public void clear() {
        pointerCount = 0;
        xVelocity = 0f;
        yVelocity = 0f;
        for (int i = 0; i < MAX_POINTERS; i++) {
            sampleCount[i] = 0;
            pointerXVelocity[i] = 0f;
            pointerYVelocity[i] = 0f;
        }
    }

    public void recycle() {
        clear();
    }

    private int indexOf(int id) {
        for (int i = 0; i < pointerCount; i++) {
            if (pointerIds[i] == id) return i;
        }
        return -1;
    }
}
