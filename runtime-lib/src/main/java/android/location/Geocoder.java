package android.location;

import android.content.Context;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Guest 侧 android.location.Geocoder（AOSP 公开面）。
 *
 * <p>能力边界：VM 无地理编码后端，{@link #isPresent()} 恒为 false，正/反查一律
 * 返回空列表——不伪造地址。调用方按 AOSP 语义自行处理「无结果」。
 */
public class Geocoder {

    private final Locale mLocale;

    public Geocoder(Context context) {
        this(context, Locale.getDefault());
    }

    public Geocoder(Context context, Locale locale) {
        mLocale = locale != null ? locale : Locale.getDefault();
    }

    public boolean isPresent() {
        return false;
    }

    public List<Address> getFromLocation(double latitude, double longitude, int maxResults)
            throws IOException {
        if (latitude < -90.0 || latitude > 90.0) {
            throw new IllegalArgumentException("latitude == " + latitude);
        }
        if (longitude < -180.0 || longitude > 180.0) {
            throw new IllegalArgumentException("longitude == " + longitude);
        }
        return new ArrayList<Address>();
    }

    public List<Address> getFromLocationName(String locationName, int maxResults)
            throws IOException {
        return new ArrayList<Address>();
    }

    public List<Address> getFromLocationName(String locationName, int maxResults,
                                             double lowerLeftLatitude,
                                             double lowerLeftLongitude,
                                             double upperRightLatitude,
                                             double upperRightLongitude)
            throws IOException {
        if (lowerLeftLatitude < -90.0 || lowerLeftLatitude > 90.0) {
            throw new IllegalArgumentException("lowerLeftLatitude == " + lowerLeftLatitude);
        }
        if (lowerLeftLongitude < -180.0 || lowerLeftLongitude > 180.0) {
            throw new IllegalArgumentException("lowerLeftLongitude == " + lowerLeftLongitude);
        }
        if (upperRightLatitude < -90.0 || upperRightLatitude > 90.0) {
            throw new IllegalArgumentException("upperRightLatitude == " + upperRightLatitude);
        }
        if (upperRightLongitude < -180.0 || upperRightLongitude > 180.0) {
            throw new IllegalArgumentException("upperRightLongitude == " + upperRightLongitude);
        }
        return new ArrayList<Address>();
    }
}
