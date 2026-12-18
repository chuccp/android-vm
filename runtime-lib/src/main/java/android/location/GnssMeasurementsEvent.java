package android.location;

/**
 * Guest 侧 android.location.GnssMeasurementsEvent（AOSP 公开面）。
 *
 * <p>能力边界：VM 无 GNSS 原始测量后端，本事件不承载任何测量数据。
 */
public final class GnssMeasurementsEvent {

    private GnssMeasurementsEvent() {
    }

    public abstract static class Callback {
        public void onGnssMeasurementsReceived(GnssMeasurementsEvent event) {
        }

        public void onStatusChanged(int status) {
        }
    }
}
