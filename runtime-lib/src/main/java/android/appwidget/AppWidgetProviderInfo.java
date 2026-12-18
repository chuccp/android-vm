package android.appwidget;

import android.content.ComponentName;
import android.os.Parcel;
import android.os.Parcelable;

public class AppWidgetProviderInfo implements Parcelable {
    public static final int RESIZE_NONE = 0;
    public static final int RESIZE_HORIZONTAL = 1;
    public static final int RESIZE_VERTICAL = 2;
    public static final int RESIZE_BOTH = 3;
    public static final int WIDGET_CATEGORY_HOME_SCREEN = 1;
    public static final int WIDGET_CATEGORY_KEYGUARD = 2;
    public static final int WIDGET_CATEGORY_SEARCHBOX = 4;
    public static final int WIDGET_FEATURE_HIDE_FROM_PICKER = 1;
    public static final int WIDGET_FEATURE_CONFIGURABLE = 4;

    public ComponentName provider;
    public ComponentName configure;
    public int minWidth;
    public int minHeight;
    public int minResizeWidth;
    public int minResizeHeight;
    public int maxResizeWidth;
    public int maxResizeHeight;
    public int updatePeriodMillis;
    public int initialLayout;
    public int initialKeyguardLayout;
    public String label;
    public int icon;
    public int previewImage;
    public int autoAdvanceViewId;
    public int resizeMode;
    public int widgetCategory;
    public int widgetFeatures;
    public String description;
    public boolean previewLayout;
    public int targetCellWidth;
    public int targetCellHeight;
    public int maxInstance;

    public AppWidgetProviderInfo() {
    }

    public AppWidgetProviderInfo(Parcel in) {
        provider = readComponentName(in);
        configure = readComponentName(in);
        minWidth = in.readInt();
        minHeight = in.readInt();
        minResizeWidth = in.readInt();
        minResizeHeight = in.readInt();
        maxResizeWidth = in.readInt();
        maxResizeHeight = in.readInt();
        updatePeriodMillis = in.readInt();
        initialLayout = in.readInt();
        initialKeyguardLayout = in.readInt();
        label = in.readString();
        icon = in.readInt();
        previewImage = in.readInt();
        autoAdvanceViewId = in.readInt();
        resizeMode = in.readInt();
        widgetCategory = in.readInt();
        widgetFeatures = in.readInt();
        description = in.readString();
        previewLayout = in.readInt() != 0;
        targetCellWidth = in.readInt();
        targetCellHeight = in.readInt();
        maxInstance = in.readInt();
    }

    private static void writeComponentName(Parcel dest, ComponentName name) {
        if (name == null) {
            dest.writeString(null);
        } else {
            dest.writeString(name.getPackageName());
            dest.writeString(name.getClassName());
        }
    }

    private static ComponentName readComponentName(Parcel in) {
        String pkg = in.readString();
        if (pkg == null) return null;
        return new ComponentName(pkg, in.readString());
    }

    @Override
    public int describeContents() {
        return 0;
    }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        writeComponentName(dest, provider);
        writeComponentName(dest, configure);
        dest.writeInt(minWidth);
        dest.writeInt(minHeight);
        dest.writeInt(minResizeWidth);
        dest.writeInt(minResizeHeight);
        dest.writeInt(maxResizeWidth);
        dest.writeInt(maxResizeHeight);
        dest.writeInt(updatePeriodMillis);
        dest.writeInt(initialLayout);
        dest.writeInt(initialKeyguardLayout);
        dest.writeString(label);
        dest.writeInt(icon);
        dest.writeInt(previewImage);
        dest.writeInt(autoAdvanceViewId);
        dest.writeInt(resizeMode);
        dest.writeInt(widgetCategory);
        dest.writeInt(widgetFeatures);
        dest.writeString(description);
        dest.writeInt(previewLayout ? 1 : 0);
        dest.writeInt(targetCellWidth);
        dest.writeInt(targetCellHeight);
        dest.writeInt(maxInstance);
    }

    public AppWidgetProviderInfo clone() {
        AppWidgetProviderInfo other = new AppWidgetProviderInfo();
        other.provider = provider;
        other.configure = configure;
        other.minWidth = minWidth;
        other.minHeight = minHeight;
        other.minResizeWidth = minResizeWidth;
        other.minResizeHeight = minResizeHeight;
        other.maxResizeWidth = maxResizeWidth;
        other.maxResizeHeight = maxResizeHeight;
        other.updatePeriodMillis = updatePeriodMillis;
        other.initialLayout = initialLayout;
        other.initialKeyguardLayout = initialKeyguardLayout;
        other.label = label;
        other.icon = icon;
        other.previewImage = previewImage;
        other.autoAdvanceViewId = autoAdvanceViewId;
        other.resizeMode = resizeMode;
        other.widgetCategory = widgetCategory;
        other.widgetFeatures = widgetFeatures;
        other.description = description;
        other.previewLayout = previewLayout;
        other.targetCellWidth = targetCellWidth;
        other.targetCellHeight = targetCellHeight;
        other.maxInstance = maxInstance;
        return other;
    }

    public static final Parcelable.Creator<AppWidgetProviderInfo> CREATOR =
            new Parcelable.Creator<AppWidgetProviderInfo>() {
                @Override
                public AppWidgetProviderInfo createFromParcel(Parcel in) {
                    return new AppWidgetProviderInfo(in);
                }

                @Override
                public AppWidgetProviderInfo[] newArray(int size) {
                    return new AppWidgetProviderInfo[size];
                }
            };
}
