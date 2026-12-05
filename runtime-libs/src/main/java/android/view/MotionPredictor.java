package android.view;

/** Predicts continuation of a recorded touch trajectory. */
public final class MotionPredictor {
    private MotionEvent previous;
    private MotionEvent latest;

    public MotionPredictor(android.content.Context context) {
        if (context == null) throw new NullPointerException("context");
    }

    public void record(MotionEvent event) {
        if (event == null) return;
        previous = latest;
        latest = MotionEvent.obtain(event);
    }

    public boolean isPredictionAvailable(int deviceId, int source) {
        return latest != null && latest.getDeviceId() == deviceId
                && latest.isFromSource(source);
    }

    public MotionEvent predict(long predictedEventTime) {
        if (latest == null) return null;
        MotionEvent out = MotionEvent.obtain(latest);
        if (previous != null && latest.getEventTime() > previous.getEventTime()) {
            long elapsed = predictedEventTime - latest.getEventTime();
            float scale = elapsed / (float) (latest.getEventTime() - previous.getEventTime());
            out.setLocation(latest.getX() + (latest.getX() - previous.getX()) * scale,
                    latest.getY() + (latest.getY() - previous.getY()) * scale);
        }
        return out;
    }
}
