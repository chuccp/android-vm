package android.location;

import android.os.Bundle;

/**
 * Guest 侧 android.location.LocationListener（AOSP API 29+ 形态：仅
 * onLocationChanged 必实现，其余为默认空实现）。
 */
public interface LocationListener {

    void onLocationChanged(Location location);

    default void onStatusChanged(String provider, int status, Bundle extras) {
    }

    default void onProviderEnabled(String provider) {
    }

    default void onProviderDisabled(String provider) {
    }
}
