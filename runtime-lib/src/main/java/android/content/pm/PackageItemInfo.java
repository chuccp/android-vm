package android.content.pm;

import android.content.res.XmlResourceParser;
import android.os.Bundle;

/**
 * AOSP android.content.pm.PackageItemInfo（lib 实现，纯 Java 数据类，零 native）。
 *
 * <p>ProviderInfo/ActivityInfo/ServiceInfo 的共同父类：清单条目里的
 * name/packageName/metaData 等身份与附加数据。
 */
public class PackageItemInfo {
    public String name;
    public String packageName;
    public int labelRes;
    public CharSequence nonLocalizedLabel;
    public int icon;
    public int banner;
    public int logo;
    public Bundle metaData;

    public PackageItemInfo() {
    }

    public PackageItemInfo(PackageItemInfo orig) {
        if (orig == null) return;
        name = orig.name;
        packageName = orig.packageName;
        labelRes = orig.labelRes;
        nonLocalizedLabel = orig.nonLocalizedLabel;
        icon = orig.icon;
        banner = orig.banner;
        logo = orig.logo;
        metaData = orig.metaData;
    }

    public CharSequence loadLabel(PackageManager pm) {
        if (nonLocalizedLabel != null) return nonLocalizedLabel;
        if (labelRes != 0 && pm != null) {
            CharSequence text = pm.getText(packageName, labelRes, null);
            if (text != null) return text;
        }
        return name;
    }

    public void writeToParcel(android.os.Parcel dest, int parcelableFlags) {
        dest.writeString(name);
        dest.writeString(packageName);
        dest.writeInt(labelRes);
        android.text.TextUtils.writeToParcel(nonLocalizedLabel, dest, parcelableFlags);
        dest.writeInt(icon);
        dest.writeInt(banner);
        dest.writeInt(logo);
        dest.writeBundle(metaData);
    }

    public XmlResourceParser loadXmlMetaData(PackageManager pm, String name) {
        if (metaData == null || pm == null || name == null) return null;
        int resid = metaData.getInt(name);
        if (resid == 0) return null;
        // AOSP 原样：appInfo 传 null（PackageManager.getXml 按 packageName 定位资源表）。
        return pm.getXml(packageName, resid, null);
    }
}
