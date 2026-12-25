package android.media;

import android.os.Parcel;
import android.os.Parcelable;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

/**
 * Guest 侧 android.media.RouteDiscoveryPreference（AOSP 公开类型补齐）。
 *
 * <p>仅保存调用方构造的路由发现偏好；实际路由发现由宿主能力决定。
 */
public final class RouteDiscoveryPreference implements Parcelable {

    public static final RouteDiscoveryPreference EMPTY =
            new Builder(Collections.emptyList(), false).build();

    private final List<String> mPreferredFeatures;
    private final boolean mActiveScan;

    private RouteDiscoveryPreference(List<String> preferredFeatures, boolean activeScan) {
        mPreferredFeatures = Collections.unmodifiableList(
                new ArrayList<>(preferredFeatures != null ? preferredFeatures : Collections.emptyList()));
        mActiveScan = activeScan;
    }

    public List<String> getPreferredFeatures() {
        return mPreferredFeatures;
    }

    public boolean shouldPerformActiveScan() {
        return mActiveScan;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(Parcel dest, int flags) {
        dest.writeStringList(mPreferredFeatures);
        dest.writeBoolean(mActiveScan);
    }

    public static final Parcelable.Creator<RouteDiscoveryPreference> CREATOR =
            new Parcelable.Creator<RouteDiscoveryPreference>() {
                @Override
                public RouteDiscoveryPreference createFromParcel(Parcel in) {
                    List<String> features = new ArrayList<>();
                    in.readStringList(features);
                    boolean activeScan = in.readBoolean();
                    return new RouteDiscoveryPreference(features, activeScan);
                }

                @Override
                public RouteDiscoveryPreference[] newArray(int size) {
                    return new RouteDiscoveryPreference[size];
                }
            };

    public static final class Builder {

        private List<String> mPreferredFeatures;
        private boolean mActiveScan;

        public Builder(List<String> preferredFeatures, boolean activeScan) {
            mPreferredFeatures = preferredFeatures != null
                    ? new ArrayList<>(preferredFeatures) : Collections.emptyList();
            mActiveScan = activeScan;
        }

        public Builder(RouteDiscoveryPreference preference) {
            this(preference != null ? preference.mPreferredFeatures : Collections.emptyList(),
                    preference != null && preference.mActiveScan);
        }

        public Builder setPreferredFeatures(List<String> preferredFeatures) {
            mPreferredFeatures = preferredFeatures != null
                    ? new ArrayList<>(preferredFeatures) : Collections.emptyList();
            return this;
        }

        public Builder setActiveScan(boolean activeScan) {
            mActiveScan = activeScan;
            return this;
        }

        public RouteDiscoveryPreference build() {
            return new RouteDiscoveryPreference(mPreferredFeatures, mActiveScan);
        }
    }
}