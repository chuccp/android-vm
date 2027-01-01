package android.view;

import android.graphics.Matrix;
import android.os.Parcel;
import android.os.Parcelable;

/**
 * 触摸事件（AOSP android.view.MotionEvent 公开面；§31.7 C 档 lib POJO——事件
 * 数据载体；多指针数组态）。
 */
public final class MotionEvent extends InputEvent {
    public static final int ACTION_MASK = 0xff;
    public static final int ACTION_DOWN = 0;
    public static final int ACTION_UP = 1;
    public static final int ACTION_MOVE = 2;
    public static final int ACTION_CANCEL = 3;
    public static final int ACTION_OUTSIDE = 4;
    public static final int ACTION_POINTER_DOWN = 5;
    public static final int ACTION_POINTER_UP = 6;
    public static final int ACTION_HOVER_MOVE = 7;
    public static final int ACTION_SCROLL = 8;
    public static final int ACTION_HOVER_ENTER = 9;
    public static final int ACTION_HOVER_EXIT = 10;
    public static final int ACTION_POINTER_INDEX_MASK = 0xff00;
    public static final int ACTION_POINTER_INDEX_SHIFT = 8;

    public static final int CLASSIFICATION_NONE = 0;
    public static final int CLASSIFICATION_AMBIGUOUS_GESTURE = 1;
    public static final int CLASSIFICATION_DEEP_PRESS = 2;
    public static final int CLASSIFICATION_TWO_FINGER_TAP = 3;

    public static final int AXIS_X = 0;
    public static final int AXIS_Y = 1;
    public static final int AXIS_PRESSURE = 2;
    public static final int AXIS_SIZE = 3;
    public static final int AXIS_TOUCH_MAJOR = 4;
    public static final int AXIS_TOUCH_MINOR = 5;
    public static final int AXIS_TOOL_MAJOR = 6;
    public static final int AXIS_TOOL_MINOR = 7;
    public static final int AXIS_ORIENTATION = 8;
    public static final int AXIS_Z = 11;
    public static final int AXIS_RZ = 12;
    public static final int AXIS_HAT_X = 15;
    public static final int AXIS_HAT_Y = 16;
    public static final int AXIS_THROTTLE = 17;
    public static final int AXIS_GAS = 22;
    public static final int AXIS_BRAKE = 23;

    public static final int TOOL_TYPE_UNKNOWN = 0;
    public static final int TOOL_TYPE_FINGER = 1;
    public static final int TOOL_TYPE_STYLUS = 2;

    public static final int EDGE_TOP = 0x00000001;
    public static final int EDGE_BOTTOM = 0x00000002;
    public static final int EDGE_LEFT = 0x00000004;
    public static final int EDGE_RIGHT = 0x00000008;

    public static final int FLAG_WINDOW_IS_OBSCURED = 0x00000001;
    public static final int FLAG_WINDOW_IS_PARTIALLY_OBSCURED = 0x00000002;
    public static final int FLAG_TAINTED = 0x80000000;

    private static final int MAX_POINTERS = 16;
    // 历史采样（输入批量合并时由 VM 填充，对齐 AOSP InputDispatcher
    // motion batching: 目标消费落后时多个 MOVE 合并为一个 MotionEvent）。
    private static final int MAX_HISTORY = 8;

    private int mHistorySize;
    private final float[] mHistoricalX = new float[MAX_HISTORY * MAX_POINTERS];
    private final float[] mHistoricalY = new float[MAX_HISTORY * MAX_POINTERS];
    private final long[] mHistoricalEventTime = new long[MAX_HISTORY];

    private final float[] mX = new float[MAX_POINTERS];
    private final float[] mY = new float[MAX_POINTERS];
    private final float[] mRawX = new float[MAX_POINTERS];
    private final float[] mRawY = new float[MAX_POINTERS];
    private final int[] mPointerIds = new int[MAX_POINTERS];
    private final int[] mToolTypes = new int[MAX_POINTERS];
    private final float[] mPressures = new float[MAX_POINTERS];
    private final float[] mAxes = new float[64];
    private int mPointerCount;
    private int mAction;
    private long mDownTime;
    private long mEventTime;
    private int mMetaState;
    private float mXPrecision = 1.0f;
    private float mYPrecision = 1.0f;
    private int mDeviceId = 0;
    private int mEdgeFlags;
    private int mSource = 0x1002;  // InputDevice.SOURCE_TOUCHSCREEN
    private int mFlags;
    private int mClassification = CLASSIFICATION_NONE;
    private boolean mRecycled;

    public MotionEvent(long downTime, long eventTime, int action, int pointerCount,
                       PointerProperties[] pointerProperties, PointerCoords[] pointerCoords,
                       int metaState, int buttonState, float xPrecision, float yPrecision,
                       int deviceId, int edgeFlags, int source, int flags) {
        this.mDownTime = downTime;
        this.mEventTime = eventTime;
        this.mAction = action;
        this.mMetaState = metaState;
        this.mXPrecision = xPrecision;
        this.mYPrecision = yPrecision;
        this.mDeviceId = deviceId;
        this.mEdgeFlags = edgeFlags;
        this.mSource = source;
        this.mFlags = flags;
        this.mPointerCount = Math.min(pointerCount, MAX_POINTERS);
        for (int i = 0; i < mPointerCount; i++) {
            this.mToolTypes[i] = TOOL_TYPE_FINGER;
            this.mPressures[i] = 1.0f;
            if (pointerProperties != null && i < pointerProperties.length && pointerProperties[i] != null) {
                this.mPointerIds[i] = pointerProperties[i].id;
                this.mToolTypes[i] = pointerProperties[i].toolType;
            } else {
                this.mPointerIds[i] = i;
            }
            if (pointerCoords != null && i < pointerCoords.length && pointerCoords[i] != null) {
                PointerCoords c = pointerCoords[i];
                this.mX[i] = c.x;
                this.mY[i] = c.y;
                this.mRawX[i] = c.x;
                this.mRawY[i] = c.y;
                this.mPressures[i] = c.pressure;
            }
        }
    }

    /** 简化构造（单指针测试面）。 */
    public MotionEvent(long downTime, long eventTime, int action, float x, float y) {
        this(downTime, eventTime, action, 1, null, null, 0, 0, 1, 1, 0, 0,
                0x1002, 0);
        this.mX[0] = x;
        this.mY[0] = y;
        this.mRawX[0] = x;
        this.mRawY[0] = y;
        this.mPointerIds[0] = 0;
        this.mToolTypes[0] = TOOL_TYPE_FINGER;
        this.mPressures[0] = 1.0f;
    }

    /** 指针属性（AOSP MotionEvent.PointerProperties）。 */
    public static final class PointerProperties {
        public int id;
        public int toolType = TOOL_TYPE_FINGER;

        public PointerProperties() {
        }

        public PointerProperties(PointerProperties o) {
            if (o != null) {
                this.id = o.id;
                this.toolType = o.toolType;
            }
        }

        public void clear() {
            this.id = 0;
            this.toolType = TOOL_TYPE_FINGER;
        }

        public void copyFrom(PointerProperties o) {
            if (o != null) {
                this.id = o.id;
                this.toolType = o.toolType;
            }
        }
    }

    /** 指针坐标（AOSP MotionEvent.PointerCoords）。 */
    public static final class PointerCoords {
        public float orientation;
        public float pressure = 1.0f;
        public float size = 1.0f;
        public float toolMajor;
        public float toolMinor;
        public float touchMajor;
        public float touchMinor;
        public float x;
        public float y;

        public PointerCoords() {
        }

        public PointerCoords(PointerCoords o) {
            copyFrom(o);
        }

        public void clear() {
            this.orientation = 0;
            this.pressure = 1.0f;
            this.size = 1.0f;
            this.toolMajor = 0;
            this.toolMinor = 0;
            this.touchMajor = 0;
            this.touchMinor = 0;
            this.x = 0;
            this.y = 0;
        }

        public void copyFrom(PointerCoords o) {
            if (o == null) return;
            this.orientation = o.orientation;
            this.pressure = o.pressure;
            this.size = o.size;
            this.toolMajor = o.toolMajor;
            this.toolMinor = o.toolMinor;
            this.touchMajor = o.touchMajor;
            this.touchMinor = o.touchMinor;
            this.x = o.x;
            this.y = o.y;
        }

        public float getAxisValue(int axis) {
            switch (axis) {
                case 0:
                    return this.x;
                case 1:
                    return this.y;
                case 2:
                    return this.pressure;
                case 3:
                    return this.size;
                case 8:
                    return this.orientation;
                default:
                    return 0;
            }
        }

        public void setAxisValue(int axis, float value) {
            switch (axis) {
                case 0:
                    this.x = value;
                    break;
                case 1:
                    this.y = value;
                    break;
                case 2:
                    this.pressure = value;
                    break;
                case 3:
                    this.size = value;
                    break;
                case 8:
                    this.orientation = value;
                    break;
                default:
                    break;
            }
        }
    }

    public static MotionEvent obtain(long downTime, long eventTime, int action,
                                     int pointerCount, PointerProperties[] pointerProperties,
                                     PointerCoords[] pointerCoords, int metaState, int buttonState,
                                     float xPrecision, float yPrecision, int deviceId,
                                     int edgeFlags, int source, int flags) {
        return new MotionEvent(downTime, eventTime, action, pointerCount, pointerProperties,
                pointerCoords, metaState, buttonState, xPrecision, yPrecision, deviceId,
                edgeFlags, source, flags);
    }

    public static MotionEvent obtain(long downTime, long eventTime, int action, float x,
                                     float y, float pressure, float size, int metaState,
                                     float xPrecision, float yPrecision, int deviceId,
                                     int edgeFlags) {
        return new MotionEvent(downTime, eventTime, action, x, y);
    }

    /**
     * AOSP 同形：DrawerLayout$ViewDragCallback.peekDrawer 用这个重载构造
     * "假装按下" 的事件。缺它会让抽屉开合直接抛 NoSuchMethodError，
     * 侧滑菜单因此永远打不开（header 也不显示）。
     */
    public static MotionEvent obtain(long downTime, long eventTime, int action,
                                     float x, float y, int metaState) {
        return new MotionEvent(downTime, eventTime, action, x, y);
    }

    public static MotionEvent obtain(long downTime, long eventTime, int action,
                                     int pointerCount, PointerCoords[] pointerCoords,
                                     int metaState, int buttonState, float xPrecision,
                                     float yPrecision, int deviceId, int edgeFlags, int source,
                                     int flags) {
        return new MotionEvent(downTime, eventTime, action, pointerCount, null, pointerCoords,
                metaState, buttonState, xPrecision, yPrecision, deviceId, edgeFlags, source,
                flags);
    }

    public static MotionEvent obtain(MotionEvent other) {
        if (other == null) return null;
        MotionEvent e = new MotionEvent(other.mDownTime, other.mEventTime, other.mAction,
                other.mPointerCount, null, null, other.mMetaState, 0, other.mXPrecision,
                other.mYPrecision, other.mDeviceId, other.mEdgeFlags, other.mSource,
                other.mFlags);
        for (int i = 0; i < other.mPointerCount; i++) {
            e.mX[i] = other.mX[i];
            e.mY[i] = other.mY[i];
            e.mRawX[i] = other.mRawX[i];
            e.mRawY[i] = other.mRawY[i];
            e.mPointerIds[i] = other.mPointerIds[i];
            e.mToolTypes[i] = other.mToolTypes[i];
            e.mPressures[i] = other.mPressures[i];
        }
        System.arraycopy(other.mAxes, 0, e.mAxes, 0, e.mAxes.length);
        return e;
    }

    public static MotionEvent obtainNoHistory(MotionEvent other) {
        return obtain(other);
    }

    public MotionEvent obtain() {
        return obtain(this);
    }

    public void recycle() {
        this.mRecycled = true;
    }

    public final int getAction() {
        return this.mAction;
    }

    public final void setAction(int action) {
        this.mAction = action;
    }

    public final int getActionMasked() {
        return this.mAction & ACTION_MASK;
    }

    public final int getActionIndex() {
        return (this.mAction & ACTION_POINTER_INDEX_MASK) >> ACTION_POINTER_INDEX_SHIFT;
    }

    public final int getPointerCount() {
        return this.mPointerCount;
    }

    public final int getPointerId(int pointerIndex) {
        return this.mPointerIds[pointerIndex];
    }

    public final int findPointerIndex(int pointerId) {
        for (int i = 0; i < this.mPointerCount; i++) {
            if (this.mPointerIds[i] == pointerId) return i;
        }
        return -1;
    }

    public final float getX() {
        return this.mX[0];
    }

    public final float getY() {
        return this.mY[0];
    }

    public final float getX(int pointerIndex) {
        return this.mX[pointerIndex];
    }

    public final float getY(int pointerIndex) {
        return this.mY[pointerIndex];
    }

    public final float getAxisValue(int axis) {
        if (axis < 0 || axis >= mAxes.length) return 0f;
        if (axis == AXIS_X) return getX();
        if (axis == AXIS_Y) return getY();
        return mAxes[axis];
    }

    public final float getAxisValue(int axis, int pointerIndex) {
        if (axis == AXIS_X || axis == AXIS_Y) {
            return axis == AXIS_X ? getX(pointerIndex) : getY(pointerIndex);
        }
        return pointerIndex == 0 ? getAxisValue(axis) : 0f;
    }

    public final float getRawAxisValue(int axis) {
        return getAxisValue(axis);
    }

    public final float getRawX() {
        return this.mRawX[0];
    }

    public final float getRawY() {
        return this.mRawY[0];
    }

    public final float getRawX(int pointerIndex) {
        return this.mRawX[pointerIndex];
    }

    public final float getRawY(int pointerIndex) {
        return this.mRawY[pointerIndex];
    }

    public void offsetLocation(float deltaX, float deltaY) {
        for (int i = 0; i < this.mPointerCount; i++) {
            this.mX[i] += deltaX;
            this.mY[i] += deltaY;
        }
    }

    public void setLocation(float x, float y) {
        float dx = x - this.mX[0];
        float dy = y - this.mY[0];
        offsetLocation(dx, dy);
    }

    public final float getPressure() {
        return getPressure(0);
    }

    public final float getPressure(int pointerIndex) {
        if (pointerIndex < 0 || pointerIndex >= mPointerCount) return 1.0f;
        return this.mPressures[pointerIndex];
    }

    public final float getSize() {
        return 1.0f;
    }

    public final float getTouchMajor() {
        return 0;
    }

    public final float getTouchMinor() {
        return 0;
    }

    public final float getToolMajor() {
        return 0;
    }

    public final float getToolMinor() {
        return 0;
    }

    public final float getOrientation() {
        return 0;
    }

    public final int getToolType(int pointerIndex) {
        if (pointerIndex < 0 || pointerIndex >= mPointerCount) return TOOL_TYPE_UNKNOWN;
        return this.mToolTypes[pointerIndex];
    }

    public final int getButtonState() {
        return 0;
    }

    public final int getMetaState() {
        return this.mMetaState;
    }

    public void setMetaState(int metaState) {
        this.mMetaState = metaState;
    }

    public final int getFlags() {
        return this.mFlags;
    }

    public final int getClassification() {
        return this.mClassification;
    }

    public final void setClassification(int classification) {
        this.mClassification = classification;
    }

    public final long getDownTime() {
        return this.mDownTime;
    }

    public void setDownTime(long downTime) {
        this.mDownTime = downTime;
    }

    public final long getEventTime() {
        return this.mEventTime;
    }

    public final int getEdgeFlags() {
        return this.mEdgeFlags;
    }

    public final void setEdgeFlags(int flags) {
        this.mEdgeFlags = flags;
    }

    public final int getSource() {
        return this.mSource;
    }

    public final void setSource(int source) {
        this.mSource = source;
    }

    public final int getDeviceId() {
        return this.mDeviceId;
    }

    /** AOSP MotionEvent.getDevice()：按 deviceId 关联 InputDevice（-1=虚拟设备）。 */
    public final android.view.InputDevice getDevice() {
        return android.view.InputDevice.getDevice(this.mDeviceId);
    }

    public final float getXPrecision() {
        return this.mXPrecision;
    }

    public final float getYPrecision() {
        return this.mYPrecision;
    }

    public void getPointerCoords(int pointerIndex, PointerCoords outPointerCoords) {
        if (outPointerCoords == null) return;
        outPointerCoords.x = this.mX[pointerIndex];
        outPointerCoords.y = this.mY[pointerIndex];
        outPointerCoords.pressure = this.mPressures[pointerIndex];
        outPointerCoords.size = 1.0f;
    }

    public void getPointerProperties(int pointerIndex, PointerProperties outPointerProperties) {
        if (outPointerProperties != null) {
            outPointerProperties.id = this.mPointerIds[pointerIndex];
            outPointerProperties.toolType = this.mToolTypes[pointerIndex];
        }
    }

    /** AOSP MotionEvent.actionToString：调试/日志用可读动作名。 */
    public static String actionToString(int action) {
        int masked = action & ACTION_MASK;
        String name;
        switch (masked) {
            case ACTION_DOWN: name = "ACTION_DOWN"; break;
            case ACTION_UP: name = "ACTION_UP"; break;
            case ACTION_MOVE: name = "ACTION_MOVE"; break;
            case ACTION_CANCEL: name = "ACTION_CANCEL"; break;
            case ACTION_OUTSIDE: name = "ACTION_OUTSIDE"; break;
            case ACTION_POINTER_DOWN: name = "ACTION_POINTER_DOWN"; break;
            case ACTION_POINTER_UP: name = "ACTION_POINTER_UP"; break;
            case ACTION_HOVER_MOVE: name = "ACTION_HOVER_MOVE"; break;
            case ACTION_SCROLL: name = "ACTION_SCROLL"; break;
            case ACTION_HOVER_ENTER: name = "ACTION_HOVER_ENTER"; break;
            case ACTION_HOVER_EXIT: name = "ACTION_HOVER_EXIT"; break;
            default: name = "ACTION_" + masked; break;
        }
        int index = (action & ACTION_POINTER_INDEX_MASK) >> ACTION_POINTER_INDEX_SHIFT;
        if (masked == ACTION_POINTER_DOWN || masked == ACTION_POINTER_UP) {
            return name + "(" + index + ")";
        }
        return name;
    }

    /** AOSP MotionEvent.transform：以 Matrix 变换当前坐标与 raw 坐标。 */
    public void transform(Matrix matrix) {
        if (matrix == null) return;
        float[] pts = new float[MAX_POINTERS * 2];
        for (int i = 0; i < mPointerCount; i++) {
            pts[i * 2] = mX[i];
            pts[i * 2 + 1] = mY[i];
        }
        matrix.mapPoints(pts);
        for (int i = 0; i < mPointerCount; i++) {
            mX[i] = pts[i * 2];
            mY[i] = pts[i * 2 + 1];
        }
        for (int i = 0; i < mPointerCount; i++) {
            pts[i * 2] = mRawX[i];
            pts[i * 2 + 1] = mRawY[i];
        }
        matrix.mapPoints(pts);
        for (int i = 0; i < mPointerCount; i++) {
            mRawX[i] = pts[i * 2];
            mRawY[i] = pts[i * 2 + 1];
        }
    }

    public final int getHistorySize() {
        return this.mHistorySize;
    }

    public final long getHistoricalEventTime(int pos) {
        if (this.mHistoricalEventTime == null || pos < 0 || pos >= this.mHistorySize) {
            return this.mEventTime;
        }
        return this.mHistoricalEventTime[pos];
    }

    public final float getHistoricalX(int pos) {
        return getHistoricalX(0, pos);
    }

    public final float getHistoricalY(int pos) {
        return getHistoricalY(0, pos);
    }

    public final float getHistoricalX(int pointerIndex, int pos) {
        if (this.mHistoricalX == null || pos < 0 || pos >= this.mHistorySize ||
                pointerIndex < 0 || pointerIndex >= MAX_POINTERS) {
            return getX(pointerIndex);
        }
        return this.mHistoricalX[pos * MAX_POINTERS + pointerIndex];
    }

    public final float getHistoricalY(int pointerIndex, int pos) {
        if (this.mHistoricalY == null || pos < 0 || pos >= this.mHistorySize ||
                pointerIndex < 0 || pointerIndex >= MAX_POINTERS) {
            return getY(pointerIndex);
        }
        return this.mHistoricalY[pos * MAX_POINTERS + pointerIndex];
    }

    public final boolean isTainted() {
        return false;
    }

    public final void setTainted(boolean tainted) {
    }

    @Override
    public String toString() {
        return "MotionEvent{" + this.mAction + " pointers=" + this.mPointerCount
                + " @(" + getX() + "," + getY() + ")}";
    }

    @Override
    public int describeContents() {
        return 0;
    }

    private MotionEvent(Parcel in) {
        mPointerCount = in.readInt();
        mAction = in.readInt();
        mDownTime = in.readLong();
        mEventTime = in.readLong();
        mMetaState = in.readInt();
        mXPrecision = in.readFloat();
        mYPrecision = in.readFloat();
        mDeviceId = in.readInt();
        mEdgeFlags = in.readInt();
        mSource = in.readInt();
        mFlags = in.readInt();
        mRecycled = in.readInt() != 0;
        copyFloatArray(in.createFloatArray(), mX);
        copyFloatArray(in.createFloatArray(), mY);
        copyFloatArray(in.createFloatArray(), mRawX);
        copyFloatArray(in.createFloatArray(), mRawY);
        copyIntArray(in.createIntArray(), mPointerIds);
        copyFloatArray(in.createFloatArray(), mAxes);
    }

    private static void copyFloatArray(float[] src, float[] dst) {
        if (src == null) return;
        System.arraycopy(src, 0, dst, 0, Math.min(src.length, dst.length));
    }

    private static void copyIntArray(int[] src, int[] dst) {
        if (src == null) return;
        System.arraycopy(src, 0, dst, 0, Math.min(src.length, dst.length));
    }

    @Override
    public void writeToParcel(Parcel out, int flags) {
        out.writeInt(mPointerCount);
        out.writeInt(mAction);
        out.writeLong(mDownTime);
        out.writeLong(mEventTime);
        out.writeInt(mMetaState);
        out.writeFloat(mXPrecision);
        out.writeFloat(mYPrecision);
        out.writeInt(mDeviceId);
        out.writeInt(mEdgeFlags);
        out.writeInt(mSource);
        out.writeInt(mFlags);
        out.writeInt(mRecycled ? 1 : 0);
        out.writeFloatArray(mX);
        out.writeFloatArray(mY);
        out.writeFloatArray(mRawX);
        out.writeFloatArray(mRawY);
        out.writeIntArray(mPointerIds);
        out.writeFloatArray(mAxes);
    }

    public static final Parcelable.Creator<MotionEvent> CREATOR =
            new Parcelable.Creator<MotionEvent>() {
                @Override
                public MotionEvent createFromParcel(Parcel in) {
                    return new MotionEvent(in);
                }

                @Override
                public MotionEvent[] newArray(int size) {
                    return new MotionEvent[size];
                }
            };
}
