package android.location;

import java.util.ArrayList;
import java.util.Iterator;
import java.util.List;

/**
 * Guest 侧 android.location.GpsStatus（AOSP 公开面）。
 *
 * <p>能力边界：VM 无 GNSS 后端，卫星集合恒为空、首次定位时间恒为
 * {@link #GPS_EVENT_STOPPED} 语义下的未定位值。
 */
public final class GpsStatus {

    public static final int GPS_EVENT_STARTED = 1;
    public static final int GPS_EVENT_STOPPED = 2;
    public static final int GPS_EVENT_FIRST_FIX = 3;
    public static final int GPS_EVENT_SATELLITE_STATUS = 4;

    public static final int MAX_SATELLITES = 255;

    private final List<GpsSatellite> mSatellites = new ArrayList<>();
    private int mTimeToFirstFix;

    public Iterable<GpsSatellite> getSatellites() {
        return new ArrayList<GpsSatellite>(mSatellites);
    }

    public int getTimeToFirstFix() {
        return mTimeToFirstFix;
    }

    public void setTimeToFirstFix(int timeToFirstFix) {
        mTimeToFirstFix = timeToFirstFix;
    }

    public void addSatellite(GpsSatellite satellite) {
        if (satellite != null) mSatellites.add(satellite);
    }

    public Iterator<GpsSatellite> satelliteIterator() {
        return new ArrayList<GpsSatellite>(mSatellites).iterator();
    }

    public interface Listener {
        void onGpsStatusChanged(int event);
    }

    public interface NmeaListener {
        void onNmeaReceived(long timestamp, String nmea);
    }
}
