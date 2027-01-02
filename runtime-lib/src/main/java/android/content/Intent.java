package android.content;

import android.os.Bundle;
import android.os.Parcelable;
import android.net.Uri;

import java.io.Serializable;
import java.util.ArrayList;
import java.util.LinkedHashSet;
import java.util.Set;

/**
 * android.content.Intent 数据面（§31.7 B 档：POJO→lib——Intent 数据面/Bundle
 * 等纯数据载体一律 lib Java 源，VM 侧不留内建；framework 钩子只持有 Intent
 * 引用）。语义按 Android Intent 数据面：action/package/flags/component +
 * Bundle extras（putExtra 族/getXxxExtra 族），toString 为 Android 形态
 * （Intent { act=... pkg=... flg=... (has extras) }）。
 */
public class Intent implements Cloneable, Parcelable {
    public static final String ACTION_VIEW = "android.intent.action.VIEW";
    public static final String ACTION_DIAL = "android.intent.action.DIAL";
    public static final String ACTION_SEND = "android.intent.action.SEND";
    public static final String ACTION_CHOOSER = "android.intent.action.CHOOSER";
    public static final String ACTION_MAIN = "android.intent.action.MAIN";
    public static final String ACTION_DEFAULT = ACTION_MAIN;
    public static final String ACTION_ANSWER = "android.intent.action.ANSWER";
    public static final String ACTION_CALL = "android.intent.action.CALL";
    public static final String ACTION_SENDTO = "android.intent.action.SENDTO";
    public static final String ACTION_SEND_MULTIPLE = "android.intent.action.SEND_MULTIPLE";
    public static final String ACTION_ATTACH_DATA = "android.intent.action.ATTACH_DATA";
    public static final String ACTION_EDIT = "android.intent.action.EDIT";
    public static final String ACTION_INSERT = "android.intent.action.INSERT";
    public static final String ACTION_DELETE = "android.intent.action.DELETE";
    public static final String ACTION_PICK = "android.intent.action.PICK";
    public static final String ACTION_GET_CONTENT = "android.intent.action.GET_CONTENT";
    public static final String ACTION_SEARCH = "android.intent.action.SEARCH";
    public static final String ACTION_WEB_SEARCH = "android.intent.action.WEB_SEARCH";
    public static final String ACTION_BOOT_COMPLETED = "android.intent.action.BOOT_COMPLETED";
    public static final String ACTION_BATTERY_LOW = "android.intent.action.BATTERY_LOW";
    public static final String ACTION_BATTERY_OKAY = "android.intent.action.BATTERY_OKAY";
    public static final String ACTION_SCREEN_ON = "android.intent.action.SCREEN_ON";
    public static final String ACTION_SCREEN_OFF = "android.intent.action.SCREEN_OFF";
    public static final String ACTION_USER_PRESENT = "android.intent.action.USER_PRESENT";
    public static final String ACTION_CLOSE_SYSTEM_DIALOGS = "android.intent.action.CLOSE_SYSTEM_DIALOGS";
    public static final String ACTION_CONFIGURATION_CHANGED = "android.intent.action.CONFIGURATION_CHANGED";
    public static final String ACTION_LOCALE_CHANGED = "android.intent.action.LOCALE_CHANGED";
    public static final String ACTION_TIME_TICK = "android.intent.action.TIME_TICK";
    public static final String ACTION_TIME_CHANGED = "android.intent.action.TIME_SET";
    public static final String ACTION_DATE_CHANGED = "android.intent.action.DATE_CHANGED";
    public static final String ACTION_TIMEZONE_CHANGED = "android.intent.action.TIMEZONE_CHANGED";
    public static final String ACTION_AIRPLANE_MODE_CHANGED = "android.intent.action.AIRPLANE_MODE";
    public static final String ACTION_PACKAGE_ADDED = "android.intent.action.PACKAGE_ADDED";
    public static final String ACTION_PACKAGE_REMOVED = "android.intent.action.PACKAGE_REMOVED";
    public static final String ACTION_PACKAGE_REPLACED = "android.intent.action.PACKAGE_REPLACED";
    public static final String ACTION_PACKAGE_CHANGED = "android.intent.action.PACKAGE_CHANGED";
    public static final String ACTION_PACKAGE_RESTARTED = "android.intent.action.PACKAGE_RESTARTED";
    public static final String ACTION_PACKAGE_DATA_CLEARED = "android.intent.action.PACKAGE_DATA_CLEARED";
    public static final String ACTION_MEDIA_MOUNTED = "android.intent.action.MEDIA_MOUNTED";
    public static final String ACTION_MEDIA_UNMOUNTED = "android.intent.action.MEDIA_UNMOUNTED";
    public static final String ACTION_MEDIA_SCANNER_SCAN_FILE = "android.intent.action.MEDIA_SCANNER_SCAN_FILE";
    public static final String CATEGORY_LAUNCHER = "android.intent.category.LAUNCHER";
    public static final String CATEGORY_DEFAULT = "android.intent.category.DEFAULT";
    public static final String CATEGORY_HOME = "android.intent.category.HOME";
    public static final String CATEGORY_BROWSABLE = "android.intent.category.BROWSABLE";
    public static final String CATEGORY_TAB = "android.intent.category.TAB";
    public static final String EXTRA_INTENT = "android.intent.extra.INTENT";
    public static final String EXTRA_TITLE = "android.intent.extra.TITLE";
    public static final int FLAG_ACTIVITY_NEW_TASK = 0x10000000;
    public static final int FLAG_ACTIVITY_SINGLE_TOP = 0x20000000;
    public static final int FLAG_ACTIVITY_CLEAR_TOP = 0x04000000;
    public static final int URI_INTENT_SCHEME = 1 << 0;
    public static final int URI_ANDROID_APP_SCHEME = 1 << 1;
    public static final int URI_ALLOW_UNSAFE = 1 << 2;

    private String mAction;
    private String mPackage;
    private String mComponentClass;
    private String mComponentPackage;
    private int mFlags;
    private Bundle mExtras;
    private Uri mData;
    private String mType;
    private Set<String> mCategories;

    public Intent() {
    }

    public Intent(String action) {
        setAction(action);
    }

    public Intent(String action, Uri uri) {
        setAction(action);
        mData = uri;
    }

    public static Intent createChooser(Intent target, CharSequence title) {
        Intent chooser = new Intent(ACTION_CHOOSER);
        chooser.putExtra(EXTRA_INTENT, target);
        chooser.putExtra(EXTRA_TITLE, title);
        return chooser;
    }

    /**
     * Intent(Context packageContext, Class&lt;?&gt; cls)：AOSP 显式组件构造
     * （component = {packageContext.getPackageName(), cls.getName()}）。
     */
    public Intent(Context packageContext, Class<?> cls) {
        if (packageContext != null && cls != null) {
            this.mComponentPackage = packageContext.getPackageName();
            this.mComponentClass = cls.getName();
        }
    }

    public Intent(Context packageContext, String className) {
        if (packageContext != null && className != null) {
            this.mComponentPackage = packageContext.getPackageName();
            this.mComponentClass = className;
        }
    }

    public Intent(Intent other) {
        if (other != null) {
            mAction = other.mAction;
            mPackage = other.mPackage;
            mComponentClass = other.mComponentClass;
            mComponentPackage = other.mComponentPackage;
            mFlags = other.mFlags;
            mData = other.mData;
            mType = other.mType;
            mExtras = other.mExtras == null ? null : new Bundle(other.mExtras);
            mCategories = other.mCategories == null ? null
                    : new LinkedHashSet<String>(other.mCategories);
        }
    }

    /**
     * AOSP Intent.cloneFilter()（COPY_MODE_FILTER）：保留用于过滤器匹配的
     * action/data/type/package/component/categories，不复制 flags/extras。
     */
    public Intent cloneFilter() {
        Intent intent = new Intent();
        intent.mAction = mAction;
        intent.mData = mData;
        intent.mType = mType;
        intent.mPackage = mPackage;
        intent.mComponentClass = mComponentClass;
        intent.mComponentPackage = mComponentPackage;
        intent.mCategories = mCategories == null ? null
                : new LinkedHashSet<String>(mCategories);
        return intent;
    }

    @Override
    public Object clone() {
        return new Intent(this);
    }

    protected Intent(android.os.Parcel source) {
        mAction = source.readString();
        mPackage = source.readString();
        mComponentPackage = source.readString();
        mComponentClass = source.readString();
        mFlags = source.readInt();
        String data = source.readString();
        mData = data == null ? null : Uri.parse(data);
        mExtras = source.readParcelable(Intent.class.getClassLoader());
    }

    // ---- action/package/component/flags 面 ----

    public String getAction() {
        return mAction;
    }

    public Intent setAction(String action) {
        mAction = action;
        return this;
    }

    public Uri getData() { return mData; }
    public String getDataString() { return mData == null ? null : mData.toString(); }
    public String getScheme() { return mData == null ? null : mData.getScheme(); }
    public String getType() { return mType; }

    public String resolveTypeIfNeeded(android.content.ContentResolver resolver) {
        return this.mType;
    }
    public Intent setType(String type) { mType = type; return this; }
    public Intent setDataAndType(Uri data, String type) {
        mData = data;
        mType = type;
        return this;
    }
    public Intent setData(Uri data) { mData = data; return this; }

    /**
     * AOSP Intent.addCategory。查询应用清单时只要求链式返回 Intent；
     * category 是否真正参与解析由宿主 PackageManager 面处理。
     */
    public Intent addCategory(String category) {
        if (category == null) {
            return this;
        }
        if (mCategories == null) {
            mCategories = new LinkedHashSet<String>();
        }
        if (!mCategories.contains(category)) {
            mCategories.add(category);
        }
        return this;
    }

    public void removeCategory(String category) {
        if (mCategories != null) {
            mCategories.remove(category);
            if (mCategories.isEmpty()) {
                mCategories = null;
            }
        }
    }

    public boolean hasCategory(String category) {
        return category != null && mCategories != null && mCategories.contains(category);
    }

    public Set<String> getCategories() {
        return mCategories;
    }


    public String getPackage() {
        return mPackage;
    }

    public Intent setPackage(String packageName) {
        mPackage = packageName;
        return this;
    }

    public Intent setClassName(String packageContext, String className) {
        mComponentPackage = packageContext;
        mComponentClass = className;
        return this;
    }

    public Intent setClassName(Context packageContext, String className) {
        if (packageContext != null) {
            mComponentPackage = packageContext.getPackageName();
        }
        mComponentClass = className;
        return this;
    }

    public Intent setClass(Context packageContext, Class<?> cls) {
        if (packageContext != null) {
            mComponentPackage = packageContext.getPackageName();
        }
        mComponentClass = cls != null ? cls.getName() : null;
        return this;
    }

    /** AOSP Intent.setComponent：显式组件地址（package + class）。 */
    public Intent setComponent(ComponentName component) {
        if (component == null) {
            mComponentPackage = null;
            mComponentClass = null;
        } else {
            mComponentPackage = component.getPackageName();
            mComponentClass = component.getClassName();
        }
        return this;
    }

    public ComponentName getComponent() {
        if (mComponentPackage == null || mComponentClass == null) {
            return null;
        }
        return new ComponentName(mComponentPackage, mComponentClass);
    }

    public String getComponentClassName() {
        return mComponentClass;
    }

    public String getComponentPackage() {
        return mComponentPackage;
    }

    public int getFlags() {
        return mFlags;
    }

    public Intent setFlags(int flags) {
        mFlags = flags;
        return this;
    }

    public Intent addFlags(int flags) {
        mFlags |= flags;
        return this;
    }

    public Intent removeFlags(int flags) {
        mFlags &= ~flags;
        return this;
    }

    private ClassLoader mExtrasClassLoader;

    public void setExtrasClassLoader(ClassLoader loader) {
        this.mExtrasClassLoader = loader;
    }

    public ClassLoader getExtrasClassLoader() {
        return this.mExtrasClassLoader;
    }

    // ---- extras 面（Bundle 承载；key 缺省 = getXxxExtra 默认值语义）----

    public Bundle getExtras() {
        return mExtras;
    }

    public Intent putExtras(Bundle extras) {
        if (extras != null) {
            extras().putAll(extras);
        }
        return this;
    }

    public Intent putExtras(Intent src) {
        if (src != null && src.mExtras != null) {
            extras().putAll(src.mExtras);
        }
        return this;
    }

    public boolean hasExtra(String name) {
        return mExtras != null && mExtras.containsKey(name);
    }

    public void removeExtra(String name) {
        if (mExtras != null) {
            mExtras.remove(name);
        }
    }

    private Bundle extras() {
        if (mExtras == null) {
            mExtras = new Bundle();
        }
        return mExtras;
    }

    // ---- putExtra 族（Android Intent 数据面标量/String/Bundle 形）----

    public Intent putExtra(String name, String value) {
        extras().putString(name, value);
        return this;
    }

    public Intent putExtra(String name, CharSequence value) {
        extras().putCharSequence(name, value);
        return this;
    }

    public Intent putExtra(String name, boolean value) {
        extras().putBoolean(name, value);
        return this;
    }

    public Intent putExtra(String name, byte value) {
        extras().putByte(name, value);
        return this;
    }

    public Intent putExtra(String name, char value) {
        extras().putChar(name, value);
        return this;
    }

    public Intent putExtra(String name, short value) {
        extras().putShort(name, value);
        return this;
    }

    public Intent putExtra(String name, int value) {
        if ("abilities".equals(name)) android.util.Log.e("IntentDbg", "putExtra abilities=" + value + " intent=" + System.identityHashCode(this));
        extras().putInt(name, value);
        return this;
    }

    public Intent putExtra(String name, long value) {
        extras().putLong(name, value);
        return this;
    }

    public Intent putExtra(String name, float value) {
        extras().putFloat(name, value);
        return this;
    }

    public Intent putExtra(String name, double value) {
        extras().putDouble(name, value);
        return this;
    }

    public Intent putExtra(String name, Bundle value) {
        extras().putBundle(name, value);
        return this;
    }

    public Intent putExtra(String name, Parcelable value) {
        extras().putParcelable(name, value);
        return this;
    }

    public Intent putExtra(String name, Serializable value) {
        extras().putSerializable(name, value);
        return this;
    }

    public Intent putParcelableArrayListExtra(String name, ArrayList<? extends Parcelable> value) {
        extras().putParcelableArrayList(name, value);
        return this;
    }

    public Intent putStringArrayListExtra(String name, ArrayList<String> value) {
        extras().putStringArrayList(name, value);
        return this;
    }

    public Intent putIntegerArrayListExtra(String name, ArrayList<Integer> value) {
        extras().putIntegerArrayList(name, value);
        return this;
    }

    public Intent putExtra(String name, byte[] value) {
        extras().putByteArray(name, value);
        return this;
    }

    public Intent putExtra(String name, String[] value) {
        extras().putStringArray(name, value);
        return this;
    }

    public Intent putExtra(String name, int[] value) {
        extras().putIntArray(name, value);
        return this;
    }

    public Intent putExtra(String name, long[] value) {
        extras().putLongArray(name, value);
        return this;
    }

    // ---- getXxxExtra 族（key 缺省返回默认值；类型错配按 Android 口径抛
    //      ClassCastException 由 Bundle get 面承接）----

    public String getStringExtra(String name) {
        return mExtras == null ? null : mExtras.getString(name);
    }

    public CharSequence getCharSequenceExtra(String name) {
        return mExtras == null ? null : mExtras.getCharSequence(name);
    }

    public boolean getBooleanExtra(String name, boolean defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getBoolean(name, defaultValue);
    }

    public byte getByteExtra(String name, byte defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getByte(name, defaultValue);
    }

    public char getCharExtra(String name, char defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getChar(name, defaultValue);
    }

    public short getShortExtra(String name, short defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getShort(name, defaultValue);
    }

    public int getIntExtra(String name, int defaultValue) {
        int r = mExtras == null ? defaultValue : mExtras.getInt(name, defaultValue);
        if ("abilities".equals(name)) android.util.Log.e("IntentDbg", "getIntExtra abilities=" + r + " intent=" + System.identityHashCode(this));
        return r;
    }

    public long getLongExtra(String name, long defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getLong(name, defaultValue);
    }

    public float getFloatExtra(String name, float defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getFloat(name, defaultValue);
    }

    public double getDoubleExtra(String name, double defaultValue) {
        return mExtras == null ? defaultValue : mExtras.getDouble(name, defaultValue);
    }

    public Bundle getBundleExtra(String name) {
        return mExtras == null ? null : mExtras.getBundle(name);
    }

    public Parcelable getParcelableExtra(String name) {
        return mExtras == null ? null : mExtras.getParcelable(name);
    }

    public <T extends Parcelable> T getParcelableExtra(String name, Class<T> clazz) {
        Parcelable value = getParcelableExtra(name);
        return clazz.isInstance(value) ? clazz.cast(value) : null;
    }

    public ArrayList<Parcelable> getParcelableArrayListExtra(String name) {
        return mExtras == null ? null : mExtras.getParcelableArrayList(name);
    }

    public <T extends Parcelable> ArrayList<T> getParcelableArrayListExtra(String name,
                                                                          Class<T> clazz) {
        return mExtras == null ? null : mExtras.getParcelableArrayList(name);
    }

    public Serializable getSerializableExtra(String name) {
        return mExtras == null ? null : mExtras.getSerializable(name);
    }

    public <T extends Serializable> T getSerializableExtra(String name, Class<T> clazz) {
        Serializable value = getSerializableExtra(name);
        return clazz.isInstance(value) ? clazz.cast(value) : null;
    }

    public ArrayList<String> getStringArrayListExtra(String name) {
        return mExtras == null ? null : mExtras.getStringArrayList(name);
    }

    public ArrayList<Integer> getIntegerArrayListExtra(String name) {
        return mExtras == null ? null : mExtras.getIntegerArrayList(name);
    }

    public String[] getStringArrayExtra(String name) {
        return mExtras == null ? null : mExtras.getStringArray(name);
    }

    public byte[] getByteArrayExtra(String name) {
        return mExtras == null ? null : mExtras.getByteArray(name);
    }

    public int[] getIntArrayExtra(String name) {
        return mExtras == null ? null : mExtras.getIntArray(name);
    }

    public long[] getLongArrayExtra(String name) {
        return mExtras == null ? null : mExtras.getLongArray(name);
    }

    public boolean filterEquals(Intent other) {
        if (other == null) return false;
        if (this == other) return true;
        if (!java.util.Objects.equals(mAction, other.mAction)) return false;
        if (!java.util.Objects.equals(mData, other.mData)) return false;
        if (!java.util.Objects.equals(mType, other.mType)) return false;
        if (!java.util.Objects.equals(mComponentPackage, other.mComponentPackage)) return false;
        if (!java.util.Objects.equals(mComponentClass, other.mComponentClass)) return false;
        if (!java.util.Objects.equals(mCategories, other.mCategories)) return false;
        return true;
    }

    public int filterHashCode() {
        int result = 17;
        result = 31 * result + (mAction == null ? 0 : mAction.hashCode());
        result = 31 * result + (mData == null ? 0 : mData.hashCode());
        result = 31 * result + (mType == null ? 0 : mType.hashCode());
        result = 31 * result + (mComponentPackage == null ? 0 : mComponentPackage.hashCode());
        result = 31 * result + (mComponentClass == null ? 0 : mComponentClass.hashCode());
        result = 31 * result + (mCategories == null ? 0 : mCategories.hashCode());
        return result;
    }

    @Override
    public int hashCode() {
        return filterHashCode();
    }

    @Override
    public boolean equals(Object o) {
        if (!(o instanceof Intent)) return false;
        Intent other = (Intent) o;
        return filterEquals(other) && mFlags == other.mFlags
                && java.util.Objects.equals(mPackage, other.mPackage);
    }

    public static final class FilterComparison {
        private final Intent mIntent;
        private final int mHashCode;

        public FilterComparison(Intent intent) {
            mIntent = new Intent(intent == null ? new Intent() : intent);
            mHashCode = mIntent.filterHashCode();
        }

        public Intent getIntent() {
            return mIntent;
        }

        @Override
        public boolean equals(Object obj) {
            if (obj == this) return true;
            if (!(obj instanceof FilterComparison)) return false;
            return mIntent.filterEquals(((FilterComparison) obj).mIntent);
        }

        @Override
        public int hashCode() {
            return mHashCode;
        }
    }

    public String toUri(int flags) {
        StringBuilder sb = new StringBuilder("intent:");
        if (mAction != null) sb.append("#Intent;action=").append(Uri.encode(mAction)).append(';');
        if (mCategories != null) {
            for (String c : mCategories) {
                if (c != null) sb.append("category=").append(Uri.encode(c)).append(';');
            }
        }
        if (mData != null) sb.append("data=").append(mData.toString()).append(';');
        if (mType != null) sb.append("type=").append(mType).append(';');
        if (mPackage != null) sb.append("package=").append(Uri.encode(mPackage)).append(';');
        if (mComponentPackage != null && mComponentClass != null) {
            sb.append("component=").append(Uri.encode(mComponentPackage + "/" + mComponentClass)).append(';');
        }
        if (mFlags != 0) sb.append("launchFlags=0x").append(Integer.toHexString(mFlags)).append(';');
        if (mExtras != null && !mExtras.isEmpty()) sb.append("hasExtras=true;");
        if ((flags & URI_INTENT_SCHEME) != 0) sb.append("end");
        return sb.toString();
    }

    @Override
    public String toString() {
        StringBuilder b = new StringBuilder("Intent {");
        if (mAction != null) b.append(" act=").append(mAction);
        if (mPackage != null) b.append(" pkg=").append(mPackage);
        if (mComponentClass != null) {
            b.append(" cmp=").append(mComponentPackage).append('/').append(mComponentClass);
        }
        if (mFlags != 0) b.append(" flg=0x").append(Integer.toHexString(mFlags));
        if (mExtras != null) b.append(" (has extras)");
        b.append(" }");
        return b.toString();
    }

    @Override public int describeContents() { return 0; }

    @Override
    public void writeToParcel(android.os.Parcel dest, int flags) {
        dest.writeString(mAction);
        dest.writeString(mPackage);
        dest.writeString(mComponentPackage);
        dest.writeString(mComponentClass);
        dest.writeInt(mFlags);
        dest.writeString(mData == null ? null : mData.toString());
        dest.writeParcelable(mExtras, flags);
    }

    public static final Parcelable.Creator<Intent> CREATOR =
            new Parcelable.Creator<Intent>() {
                @Override public Intent createFromParcel(android.os.Parcel source) {
                    return new Intent(source);
                }
                @Override public Intent[] newArray(int size) { return new Intent[size]; }
            };

    public class ShortcutIconResource implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;
        public java.lang.String packageName = null;
        public java.lang.String resourceName = null;

        public ShortcutIconResource() {
        }

        public static android.content.Intent.ShortcutIconResource fromContext(android.content.Context a0, int a1) {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }

        public java.lang.String toString() {
            return null;
        }
    }
}
