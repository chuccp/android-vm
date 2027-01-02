package android.content;

import android.os.Parcel;

/**
 * Guest 侧 android.content.ComponentName（lib owner）。
 *
 * <p>包名 + 类名的组件标识；PackageManager 的查询面与 Intent 解析都以它为准。
 */
public final class ComponentName implements java.io.Serializable, Cloneable, Comparable<ComponentName> {

    private static final long serialVersionUID = -6413076203633885608L;

    private final String mPackage;
    private final String mClass;

    public ComponentName(String pkg, String cls) {
        mPackage = pkg == null ? "" : pkg;
        mClass = cls == null ? "" : cls;
    }

    public ComponentName(Context pkg, String cls) {
        mPackage = pkg == null || pkg.getPackageName() == null ? "" : pkg.getPackageName();
        mClass = cls == null ? "" : cls;
    }

    public ComponentName(Context pkg, Class<?> cls) {
        mPackage = pkg == null || pkg.getPackageName() == null ? "" : pkg.getPackageName();
        mClass = cls == null ? "" : cls.getName();
    }

    public String getPackageName() {
        return mPackage;
    }

    public String getClassName() {
        return mClass;
    }

    public String getShortClassName() {
        int index = mClass.lastIndexOf('.');
        return index >= 0 ? mClass.substring(index + 1) : mClass;
    }

    public String toShortString() {
        return "{" + mPackage + "/" + mClass + "}";
    }

    public String flattenToString() {
        return mPackage + "/" + mClass;
    }

    public String flattenToShortString() {
        return mPackage + "/" + getShortClassName();
    }

    public static ComponentName unflattenFromString(String str) {
        if (str == null) return null;
        int index = str.indexOf('/');
        if (index <= 0 || index >= str.length() - 1) return null;
        String pkg = str.substring(0, index);
        String cls = str.substring(index + 1);
        if (cls.startsWith(".")) cls = pkg + cls;
        return new ComponentName(pkg, cls);
    }

    public static ComponentName createRelative(android.content.Context pkg, String cls) {
        String packageName = pkg != null ? pkg.getPackageName() : null;
        if (cls != null && cls.length() > 0 && cls.charAt(0) == '.') {
            cls = packageName + cls;
        }
        return new ComponentName(packageName, cls);
    }

    public static ComponentName createRelative(String pkg, String cls) {
        if (cls != null && cls.startsWith(".")) return new ComponentName(pkg, pkg + cls);
        return new ComponentName(pkg, cls);
    }

    public void writeToParcel(Parcel out, int flags) {
    }

    @Override
    public ComponentName clone() {
        return new ComponentName(mPackage, mClass);
    }

    @Override
    public boolean equals(Object obj) {
        if (!(obj instanceof ComponentName)) return false;
        ComponentName other = (ComponentName) obj;
        return mPackage.equals(other.mPackage) && mClass.equals(other.mClass);
    }

    @Override
    public int hashCode() {
        return mPackage.hashCode() + mClass.hashCode();
    }

    @Override
    public int compareTo(ComponentName other) {
        int result = mPackage.compareTo(other == null ? "" : other.mPackage);
        return result != 0 ? result : mClass.compareTo(other == null ? "" : other.mClass);
    }

    @Override
    public String toString() {
        return "ComponentInfo{" + mPackage + "/" + mClass + "}";
    }
}
