package android.view;

import android.content.Context;
import android.hardware.Sensor;
import android.hardware.SensorEvent;
import android.hardware.SensorEventListener;
import android.hardware.SensorListener;
import android.hardware.SensorManager;

/** Legacy orientation listener backed by the VM accelerometer bridge. */
public abstract class OrientationListener implements SensorListener, SensorEventListener {
    public static final int ORIENTATION_UNKNOWN = -1;
    private final SensorManager sensorManager;
    private boolean enabled;

    public OrientationListener(Context context) {
        this(context, SensorManager.SENSOR_DELAY_NORMAL);
    }

    public OrientationListener(Context context, int rate) {
        sensorManager = (SensorManager) context.getSystemService(Context.SENSOR_SERVICE);
    }

    public void enable() {
        Sensor accelerometer = sensorManager.getDefaultSensor(Sensor.TYPE_ACCELEROMETER);
        if (accelerometer != null) {
            enabled = sensorManager.registerListener(this, accelerometer,
                    SensorManager.SENSOR_DELAY_NORMAL);
        }
    }

    public void disable() {
        if (enabled) sensorManager.unregisterListener(this);
        enabled = false;
    }

    public abstract void onOrientationChanged(int orientation);

    @Override public void onSensorChanged(int sensor, float[] values) {
        update(3, values);
    }
    @Override public void onAccuracyChanged(int sensor, int accuracy) { }

    @Override public void onSensorChanged(SensorEvent event) {
        if (event.sensor != null && event.sensor.getType() == Sensor.TYPE_ACCELEROMETER) {
            update(event.sensor.getType(), event.values);
        }
    }

    @Override public void onAccuracyChanged(Sensor sensor, int accuracy) { }

    private void update(int sensor, float[] values) {
        if (sensor != Sensor.TYPE_ACCELEROMETER || values == null || values.length < 3) return;
        float x = values[0];
        float y = values[1];
        float z = values[2];
        if (Math.abs(x) < 0.01f && Math.abs(y) < 0.01f && Math.abs(z) < 0.01f) {
            onOrientationChanged(ORIENTATION_UNKNOWN);
            return;
        }
        float horizontal = (float) Math.hypot(x, y);
        int heading = Math.round((float) Math.toDegrees(Math.atan2(-x, y)));
        if (heading < 0) heading += 360;
        int pitch = Math.round((float) Math.toDegrees(Math.atan2(-z, horizontal)));
        if (pitch <= -45) heading = 0;
        else if (pitch >= 45) heading = 180;
        onOrientationChanged(heading);
    }
}
