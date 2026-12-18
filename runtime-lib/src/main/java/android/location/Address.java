package android.location;

import java.util.HashMap;
import java.util.Locale;
import java.util.Map;

/**
 * Guest 侧 android.location.Address（AOSP 公开面）。
 *
 * <p>纯数据载体：地理编码结果的一行地址。VM 无地理编码后端，实例只能由调用方
 * 自行填充（Geocoder 返回空列表，不伪造地址）。
 */
public class Address {

    private final Locale mLocale;
    private String mCountryCode;
    private String mCountryName;
    private String mAdminArea;
    private String mSubAdminArea;
    private String mLocality;
    private String mSubLocality;
    private String mThoroughfare;
    private String mSubThoroughfare;
    private String mPostalCode;
    private String mPhone;
    private String mUrl;
    private double mLatitude;
    private double mLongitude;
    private boolean mHasLatitude;
    private boolean mHasLongitude;
    private final Map<Integer, String> mAddressLines = new HashMap<>();

    public Address(Locale locale) {
        mLocale = locale;
    }

    public Address(Locale locale, int maxAddressLineIndex) {
        mLocale = locale;
    }

    public Locale getLocale() {
        return mLocale;
    }

    public int getMaxAddressLineIndex() {
        int max = -1;
        for (Integer key : mAddressLines.keySet()) {
            if (key != null && key > max) max = key;
        }
        return max;
    }

    public String getAddressLine(int index) {
        if (index < 0) throw new IllegalArgumentException("index = " + index);
        return mAddressLines.get(index);
    }

    public void setAddressLine(int index, String line) {
        if (index < 0) throw new IllegalArgumentException("index = " + index);
        mAddressLines.put(index, line);
    }

    public String getCountryCode() {
        return mCountryCode;
    }

    public void setCountryCode(String countryCode) {
        mCountryCode = countryCode;
    }

    public String getCountryName() {
        return mCountryName;
    }

    public void setCountryName(String countryName) {
        mCountryName = countryName;
    }

    public String getAdminArea() {
        return mAdminArea;
    }

    public void setAdminArea(String adminArea) {
        mAdminArea = adminArea;
    }

    public String getSubAdminArea() {
        return mSubAdminArea;
    }

    public void setSubAdminArea(String subAdminArea) {
        mSubAdminArea = subAdminArea;
    }

    public String getLocality() {
        return mLocality;
    }

    public void setLocality(String locality) {
        mLocality = locality;
    }

    public String getSubLocality() {
        return mSubLocality;
    }

    public void setSubLocality(String subLocality) {
        mSubLocality = subLocality;
    }

    public String getThoroughfare() {
        return mThoroughfare;
    }

    public void setThoroughfare(String thoroughfare) {
        mThoroughfare = thoroughfare;
    }

    public String getSubThoroughfare() {
        return mSubThoroughfare;
    }

    public void setSubThoroughfare(String subThoroughfare) {
        mSubThoroughfare = subThoroughfare;
    }

    public String getPostalCode() {
        return mPostalCode;
    }

    public void setPostalCode(String postalCode) {
        mPostalCode = postalCode;
    }

    public String getPhone() {
        return mPhone;
    }

    public void setPhone(String phone) {
        mPhone = phone;
    }

    public String getUrl() {
        return mUrl;
    }

    public void setUrl(String url) {
        mUrl = url;
    }

    public boolean hasLatitude() {
        return mHasLatitude;
    }

    public double getLatitude() {
        return mLatitude;
    }

    public void setLatitude(double latitude) {
        mLatitude = latitude;
        mHasLatitude = true;
    }

    public void clearLatitude() {
        mLatitude = 0.0;
        mHasLatitude = false;
    }

    public boolean hasLongitude() {
        return mHasLongitude;
    }

    public double getLongitude() {
        return mLongitude;
    }

    public void setLongitude(double longitude) {
        mLongitude = longitude;
        mHasLongitude = true;
    }

    public void clearLongitude() {
        mLongitude = 0.0;
        mHasLongitude = false;
    }

    @Override
    public String toString() {
        StringBuilder s = new StringBuilder();
        s.append("Address[addressLines=[");
        for (int i = 0; i <= getMaxAddressLineIndex(); i++) {
            if (i > 0) s.append(',');
            s.append(getAddressLine(i));
        }
        s.append("]");
        if (mCountryCode != null) s.append(" countryCode=").append(mCountryCode);
        if (mCountryName != null) s.append(" countryName=").append(mCountryName);
        if (mAdminArea != null) s.append(" adminArea=").append(mAdminArea);
        if (mSubAdminArea != null) s.append(" subAdminArea=").append(mSubAdminArea);
        if (mLocality != null) s.append(" locality=").append(mLocality);
        if (mSubLocality != null) s.append(" subLocality=").append(mSubLocality);
        if (mThoroughfare != null) s.append(" thoroughfare=").append(mThoroughfare);
        if (mSubThoroughfare != null) s.append(" subThoroughfare=").append(mSubThoroughfare);
        if (mPostalCode != null) s.append(" postalCode=").append(mPostalCode);
        if (mPhone != null) s.append(" phone=").append(mPhone);
        if (mUrl != null) s.append(" url=").append(mUrl);
        s.append("]");
        return s.toString();
    }
}
