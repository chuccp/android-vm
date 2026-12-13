package android.view;

/**
 * Guest 侧 android.view.VelocityTracker（lib 实现，AOSP 方法面）。
 *
 * <p>只承载速度状态：按指针记录最近两次采样点，computeCurrentVelocity 时用
 * (dx / dt) * 1000 换算成 px/s（units 口径同 AOSP：1 表示每秒像素）。
 *
 * <p>缺失时 androidx ViewDragHelper（DrawerLayout 的拖动实现）在
 * addMovement 处抛 NoClassDefFoundError，整条触摸分发失败——侧滑抽屉
 * 因此永远打不开，菜单 header 也不会出现。
 */
public final class VelocityTracker {

    private static final int MAX_POINTERS = 8;

    private final int[] pointerIds = new int[MAX_POINTERS];
    private final float[] lastX = new float[MAX_POINTERS];
    private final float[] lastY = new float[MAX_POINTERS];
    private final long[] lastTime = new long[MAX_POINTERS];
    private final float[] prevX = new float[MAX_POINTERS];
    private final float[] prevY = new float[MAX_POINTERS];
    private final long[] prevTime = new long[MAX_POINTERS];
    private final int[] count = new int[MAX_POINTERS];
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
        for (int i = 0; i < pointers; i++) {
            final int id = event.getPointerId(i);
            int slot = indexOf(id);
            if (slot < 0) {
                if (pointerCount >= MAX_POINTERS) continue;
                slot = pointerCount++;
                pointerIds[slot] = id;
                count[slot] = 0;
            }
            prevX[slot] = lastX[slot];
            prevY[slot] = lastY[slot];
            prevTime[slot] = lastTime[slot];
            lastX[slot] = event.getX(i);
            lastY[slot] = event.getY(i);
            lastTime[slot] = event.getEventTime();
            if (count[slot] < 2) count[slot]++;
        }
    }

    public void computeCurrentVelocity(int units) {
        computeCurrentVelocity(units, Float.MAX_VALUE);
    }

    public void computeCurrentVelocity(int units, float maxVelocity) {
        for (int slot = 0; slot < pointerCount; slot++) {
            if (count[slot] < 2) continue;
            final long dt = lastTime[slot] - prevTime[slot];
            if (dt <= 0L) continue;
            final float vx = (lastX[slot] - prevX[slot]) * 1000f / (float) dt * (float) units;
            final float vy = (lastY[slot] - prevY[slot]) * 1000f / (float) dt * (float) units;
            xVelocity = clamp(vx, maxVelocity);
            yVelocity = clamp(vy, maxVelocity);
            return;  // AOSP：getX/YVelocity() 取最后计算的指针
        }
        xVelocity = 0f;
        yVelocity = 0f;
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
        return indexOf(id) < 0 ? 0f : xVelocity;
    }

    public float getYVelocity(int id) {
        return indexOf(id) < 0 ? 0f : yVelocity;
    }

    public void clear() {
        pointerCount = 0;
        xVelocity = 0f;
        yVelocity = 0f;
        for (int i = 0; i < MAX_POINTERS; i++) count[i] = 0;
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
