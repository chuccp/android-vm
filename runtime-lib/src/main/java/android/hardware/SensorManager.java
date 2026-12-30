package android.hardware;

import android.os.Handler;
import android.os.Looper;

import java.util.ArrayList;
import java.util.List;

/**
 * 传感器服务（AOSP android.hardware.SensorManager 公开面）。
 *
 * <p>宿主桥接：宿主 {@code SensorBridge} 注册真实 SensorManager 监听，把传感器
 * 描述表与实时事件推入 VM；本类经 {@link VmHostSensors} 轮询事件，在 guest 主
 * 会话线程回调 {@link SensorEventListener}（真数据/真时间戳，不伪造设备）。
 *
 * <p>线程语义：AOSP 在下发注册线程的 Looper 回调；本实现统一在 guest 主
 * Looper 派发（registerListener 的 Handler 参数保留签名，派发线程同主线程）。
 */
public class SensorManager {
    public static final String SENSOR_SERVICE = "sensor";
    public static final int SENSOR_DELAY_FASTEST = 0;
    public static final int SENSOR_DELAY_GAME = 1;
    public static final int SENSOR_DELAY_UI = 2;
    public static final int SENSOR_DELAY_NORMAL = 3;

    private static final Object sLock = new Object();
    private static final List<Record> sRecords = new ArrayList<>();
    private static final List<Sensor> sSensors = new ArrayList<>();
    private static final Sensor[] sSensorByType = new Sensor[64];
    private static final float[] sValues = new float[16];
    private static final long[] sStamp = new long[2];
    private static boolean sSensorsLoaded;
    private static boolean sPumping;
    private static boolean sRecordsDirty = true;
    private static Record[] sSnapshot = new Record[0];
    private static final SensorEvent[] sEventCache = new SensorEvent[64];
    private static final Handler sHandler = new Handler(Looper.getMainLooper());

    private static final class Record {
        final SensorEventListener listener;
        final int type;

        Record(SensorEventListener listener, int type) {
            this.listener = listener;
            this.type = type;
        }
    }

    private static final Runnable sPump = new Runnable() {
        @Override
        public void run() {
            dispatchPending();
            synchronized (sLock) {
                if (sRecords.isEmpty()) {
                    sPumping = false;
                    return;
                }
            }
            sHandler.postDelayed(this, 16);
        }
    };

    /** 宿主描述表 -> Sensor 实例表（一次装载；空表 = 宿主无传感器）。 */
    private static void ensureSensors() {
        synchronized (sLock) {
            if (sSensorsLoaded) return;
            sSensorsLoaded = true;
            String encoded = VmHostSensors.list();
            if (encoded == null || encoded.isEmpty()) return;
            for (String line : encoded.split("\n")) {
                if (line.isEmpty()) continue;
                String[] f = line.split("\\|", -1);
                if (f.length < 8) continue;
                Sensor s = new Sensor();
                try {
                    s.type = Integer.parseInt(f[0]);
                    s.name = f[1];
                    s.vendor = f[2];
                    s.version = Integer.parseInt(f[3]);
                    s.maxRange = Float.parseFloat(f[4]);
                    s.resolution = Float.parseFloat(f[5]);
                    s.power = Float.parseFloat(f[6]);
                    s.minDelay = Integer.parseInt(f[7]);
                } catch (Throwable ignored) {
                    continue;
                }
                sSensors.add(s);
                if (s.type >= 0 && s.type < sSensorByType.length) {
                    sSensorByType[s.type] = s;
                }
            }
        }
    }

    private static Sensor findSensor(int type) {
        synchronized (sLock) {
            if (type >= 0 && type < sSensorByType.length) {
                return sSensorByType[type];
            }
            for (Sensor s : sSensors) {
                if (s.type == type) return s;
            }
        }
        return null;
    }

    private static Record[] snapshotLocked() {
        if (sRecordsDirty) {
            sSnapshot = sRecords.toArray(new Record[0]);
            sRecordsDirty = false;
        }
        return sSnapshot;
    }

    /** 宿主事件泵：一次排空队列，按注册类型派发（主 Looper 线程）。 */
    private static void dispatchPending() {
        ensureSensors();
        while (true) {
            int type = VmHostSensors.pollEvent(sValues, sStamp);
            if (type < 0) break;
            Record[] snapshot;
            synchronized (sLock) {
                snapshot = snapshotLocked();
            }
            boolean matched = false;
            for (int i = 0; i < snapshot.length; i++) {
                Record r = snapshot[i];
                if (r.type == Sensor.TYPE_ALL || r.type == type) {
                    matched = true;
                    break;
                }
            }
            if (!matched) continue;
            int count = (int) sStamp[1];
            if (count < 0) count = 0;
            if (count > sValues.length) count = sValues.length;
            int size = count > 0 ? count : 1;
            Sensor sensor = findSensor(type);
            SensorEvent event = null;
            if (type >= 0 && type < sEventCache.length) event = sEventCache[type];
            if (event == null || event.values.length != size || event.sensor != sensor) {
                event = new SensorEvent(sensor, new float[size], 0, 0);
                if (type >= 0 && type < sEventCache.length) sEventCache[type] = event;
            }
            System.arraycopy(sValues, 0, event.values, 0, count);
            event.timestamp = sStamp[0];
            if (sEventLogCount < 3) {
                sEventLogCount++;
                try {
                    android.util.Log.i("NestVmGuestSensor", "event type=" + type
                            + " count=" + count + " listeners=" + snapshot.length);
                } catch (Throwable ignored) {
                }
            }
            for (int i = 0; i < snapshot.length; i++) {
                Record r = snapshot[i];
                if (r.type != Sensor.TYPE_ALL && r.type != type) continue;
                try {
                    r.listener.onSensorChanged(event);
                } catch (Throwable ignored) {
                }
            }
        }
    }

    public List<Sensor> getSensorList(int type) {
        ensureSensors();
        List<Sensor> out = new ArrayList<>();
        synchronized (sLock) {
            for (Sensor s : sSensors) {
                if (type == Sensor.TYPE_ALL || s.type == type) out.add(s);
            }
        }
        return out;
    }

    public Sensor getDefaultSensor(int type) {
        ensureSensors();
        return findSensor(type);
    }

    public Sensor getDefaultSensor(int type, boolean wakeUp) {
        return getDefaultSensor(type);
    }

    public boolean registerListener(SensorEventListener listener, Sensor sensor, int rateUs) {
        return register(listener, sensor);
    }

    public boolean registerListener(SensorEventListener listener, Sensor sensor, int rateUs,
                                    int maxLatency) {
        return register(listener, sensor);
    }

    public boolean registerListener(SensorEventListener listener, Sensor sensor, int rateUs,
                                    Handler handler) {
        return register(listener, sensor);
    }

    public boolean registerListener(SensorEventListener listener, Sensor sensor, int rateUs,
                                    int maxLatency, Handler handler) {
        return register(listener, sensor);
    }

    private static int sEventLogCount;

    private boolean register(SensorEventListener listener, Sensor sensor) {
        if (listener == null) return false;
        final int type = sensor == null ? Sensor.TYPE_ALL : sensor.type;
        synchronized (sLock) {
            sRecords.add(new Record(listener, type));
            sRecordsDirty = true;
            if (!sPumping) {
                sPumping = true;
                sHandler.post(sPump);
            }
        }
        try {
            android.util.Log.i("NestVmGuestSensor", "register type=" + type
                    + " name=" + (sensor != null ? sensor.name : "all"));
        } catch (Throwable ignored) {
        }
        return true;
    }

    public void unregisterListener(SensorEventListener listener) {
        if (listener == null) return;
        synchronized (sLock) {
            for (int i = sRecords.size() - 1; i >= 0; i--) {
                if (sRecords.get(i).listener == listener) {
                    sRecords.remove(i);
                    sRecordsDirty = true;
                }
            }
        }
    }

    public void unregisterListener(SensorEventListener listener, Sensor sensor) {
        if (listener == null) return;
        final int type = sensor == null ? Sensor.TYPE_ALL : sensor.type;
        synchronized (sLock) {
            for (int i = sRecords.size() - 1; i >= 0; i--) {
                Record r = sRecords.get(i);
                if (r.listener == listener && r.type == type) {
                    sRecords.remove(i);
                    sRecordsDirty = true;
                }
            }
        }
    }

    public void unregisterListener(SensorEventListener listener, int sensorType) {
        if (listener == null) return;
        synchronized (sLock) {
            for (int i = sRecords.size() - 1; i >= 0; i--) {
                Record r = sRecords.get(i);
                if (r.listener == listener && r.type == sensorType) {
                    sRecords.remove(i);
                    sRecordsDirty = true;
                }
            }
        }
    }

    public static boolean getRotationMatrix(float[] R, float[] I,
                                            float[] gravity, float[] geomagnetic) {
        if (R == null || R.length < 9 || gravity == null || gravity.length < 3) {
            return false;
        }
        final float ax = gravity[0], ay = gravity[1], az = gravity[2];
        final float normA = (float) Math.sqrt(ax * ax + ay * ay + az * az);
        if (normA < 1.0e-6f) return false;
        final float Ax = ax / normA, Ay = ay / normA, Az = az / normA;
        float Ex = 0f, Ey = 0f, Ez = 0f;
        final boolean hasMag = geomagnetic != null && geomagnetic.length >= 3;
        if (hasMag) {
            final float mx = geomagnetic[0], my = geomagnetic[1], mz = geomagnetic[2];
            final float Hx = my * Az - mz * Ay;
            final float Hy = mz * Ax - mx * Az;
            final float Hz = mx * Ay - my * Ax;
            final float normH = (float) Math.sqrt(Hx * Hx + Hy * Hy + Hz * Hz);
            if (normH < 0.1f) return false;
            Ex = Hx / normH;
            Ey = Hy / normH;
            Ez = Hz / normH;
        } else {
            // 无磁力计时按 AOSP 约定取与重力正交的任意稳定基。
            if (Math.abs(Ax) < 0.9f) {
                Ex = 0f; Ey = Az; Ez = -Ay;
            } else {
                Ex = -Az; Ey = 0f; Ez = Ax;
            }
            final float n = (float) Math.sqrt(Ex * Ex + Ey * Ey + Ez * Ez);
            if (n < 0.1f) return false;
            Ex /= n; Ey /= n; Ez /= n;
        }
        final float Nx = Ay * Ez - Az * Ey;
        final float Ny = Az * Ex - Ax * Ez;
        final float Nz = Ax * Ey - Ay * Ex;
        R[0] = Ex; R[1] = Ey; R[2] = Ez;
        R[3] = Nx; R[4] = Ny; R[5] = Nz;
        R[6] = Ax; R[7] = Ay; R[8] = Az;
        if (I != null && I.length >= 9 && hasMag) {
            final float mu = geomagnetic[0] * Nx + geomagnetic[1] * Ny
                    + geomagnetic[2] * Nz;
            final float md = geomagnetic[0] * Ax + geomagnetic[1] * Ay
                    + geomagnetic[2] * Az;
            I[0] = Nx; I[1] = Ny; I[2] = Nz;
            I[3] = 0f; I[4] = 0f; I[5] = 0f;
            I[6] = Ax; I[7] = Ay; I[8] = Az;
            // 倾斜矩阵完整计算：绕 X 轴旋转 -inclination。
            final float inclination = (float) Math.atan2(mu, md);
            final float c = (float) Math.cos(inclination);
            final float s = (float) Math.sin(inclination);
            I[3] = c; I[4] = -s;
            I[5] = s; I[6] = c;
        }
        return true;
    }

    public static float[] getOrientation(float[] R, float[] values) {
        if (values == null || values.length < 3) values = new float[3];
        if (R == null || R.length < 9) {
            values[0] = 0f; values[1] = 0f; values[2] = 0f;
            return values;
        }
        values[0] = (float) Math.atan2(R[1], R[4]);
        values[1] = (float) Math.asin(Math.max(-1f, Math.min(1f, -R[7])));
        values[2] = (float) Math.atan2(-R[6], R[8]);
        return values;
    }

    public static float getInclination(float[] I) {
        if (I == null || I.length < 6) return 0f;
        return (float) Math.atan2(I[5], I[4]);
    }

    public static boolean remapCoordinateSystem(float[] inR, int X, int Y,
                                                float[] outR) {
        if (inR == null || outR == null || inR.length < 9 || outR.length < 9) {
            return false;
        }
        float[] r = inR.clone();
        // X/Y 轴常量与 AOSP SensorManager.AXIS_* 一致：X=1,Y=2,Z=3。
        int axisX = X, axisY = Y;
        if (axisX == axisY || axisX < 1 || axisX > 3 || axisY < 1 || axisY > 3) {
            return false;
        }
        int signX = axisX > 0 ? 1 : -1;
        int signY = axisY > 0 ? 1 : -1;
        int ax = Math.abs(axisX) - 1;
        int ay = Math.abs(axisY) - 1;
        int az = 3 - ax - ay;
        outR[0] = signX * r[ax]; outR[1] = signX * r[3 + ax]; outR[2] = signX * r[6 + ax];
        outR[3] = signY * r[ay]; outR[4] = signY * r[3 + ay]; outR[5] = signY * r[6 + ay];
        float cross = signX * signY * (ax < ay ? 1 : -1);
        outR[6] = cross * r[az]; outR[7] = cross * r[3 + az]; outR[8] = cross * r[6 + az];
        return true;
    }

    public static void getRotationMatrixFromVector(float[] R, float[] rotationVector) {
        if (R == null || R.length < 9 || rotationVector == null || rotationVector.length < 3) {
            return;
        }
        float q0, q1, q2, q3;
        if (rotationVector.length >= 4) {
            q1 = rotationVector[0]; q2 = rotationVector[1];
            q3 = rotationVector[2]; q0 = rotationVector[3];
        } else {
            q1 = rotationVector[0]; q2 = rotationVector[1]; q3 = rotationVector[2];
            float sq = 1f - q1 * q1 - q2 * q2 - q3 * q3;
            q0 = sq > 0f ? (float) Math.sqrt(sq) : 0f;
        }
        final float sq = q1 * q1 + q2 * q2 + q3 * q3 + q0 * q0;
        final float s = sq > 0f ? 2f / sq : 0f;
        R[0] = 1f - s * (q2 * q2 + q3 * q3);
        R[1] = s * (q1 * q2 - q0 * q3);
        R[2] = s * (q1 * q3 + q0 * q2);
        R[3] = s * (q1 * q2 + q0 * q3);
        R[4] = 1f - s * (q1 * q1 + q3 * q3);
        R[5] = s * (q2 * q3 - q0 * q1);
        R[6] = s * (q1 * q3 - q0 * q2);
        R[7] = s * (q2 * q3 + q0 * q1);
        R[8] = 1f - s * (q1 * q1 + q2 * q2);
    }

    public class DynamicSensorCallback {


        public DynamicSensorCallback() {
        }

        public void onDynamicSensorConnected(android.hardware.Sensor a0) {
        }

        public void onDynamicSensorDisconnected(android.hardware.Sensor a0) {
        }
    }
}
