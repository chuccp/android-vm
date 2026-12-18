package android.location;

/**
 * Guest 侧 android.location.GnssNavigationMessage（AOSP 公开面）。
 *
 * <p>能力边界：VM 无 GNSS 导航电文后端，数据字节数组恒为空。
 */
public final class GnssNavigationMessage {

    public static final int TYPE_UNKNOWN = 0;
    public static final int TYPE_GPS_L1CA = 1;
    public static final int TYPE_GPS_L2CNAV = 2;
    public static final int TYPE_GPS_L5CNAV = 3;
    public static final int TYPE_GPS_CNAV = 4;
    public static final int TYPE_GLONASS_L1CA = 5;
    public static final int TYPE_BEIDOU_D1 = 6;
    public static final int TYPE_BEIDOU_D2 = 7;
    public static final int TYPE_GALILEO_FNAV = 8;
    public static final int TYPE_GALILEO_INAV = 9;
    public static final int TYPE_GALILEO_CNAV = 10;
    public static final int TYPE_QZSS_L1CA = 11;
    public static final int TYPE_QZSS_L2CNAV = 12;
    public static final int TYPE_QZSS_L5CNAV = 13;
    public static final int TYPE_QZSS_CNAV = 14;
    public static final int TYPE_IRNSS_L5CA = 15;

    public static final int STATUS_UNKNOWN = 0;
    public static final int STATUS_PARITY_PASSED = 1;
    public static final int STATUS_PARITY_FAILED = 2;

    private int mType = TYPE_UNKNOWN;
    private int mSvid;
    private int mSubmessageId;
    private byte[] mData = new byte[0];

    public int getType() {
        return mType;
    }

    public void setType(int type) {
        mType = type;
    }

    public int getSvid() {
        return mSvid;
    }

    public void setSvid(int svid) {
        mSvid = svid;
    }

    public int getSubmessageId() {
        return mSubmessageId;
    }

    public void setSubmessageId(int submessageId) {
        mSubmessageId = submessageId;
    }

    public byte[] getData() {
        return mData;
    }

    public void setData(byte[] data) {
        mData = data == null ? new byte[0] : data;
    }

    public abstract static class Callback {
        public void onGnssNavigationMessageReceived(GnssNavigationMessage message) {
        }

        public void onStatusChanged(int status) {
        }
    }
}
