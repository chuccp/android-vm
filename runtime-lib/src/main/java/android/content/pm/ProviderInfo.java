package android.content.pm;

/**
 * AOSP android.content.pm.ProviderInfo：清单 <provider> 的元数据投影。
 *
 * <p>它是 ContentProvider 的"说明书"：AOSP ActivityThread.installContentProviders
 * 用它实例化 provider 并调 attachInfo(context, info)；FileProvider 读
 * grantUriPermissions / metaData，ContentResolver 读 read/writePermission 做校验。
 *
 * <p>纯 Java 数据类（AOSP 同样没有 native），字段面 = 清单属性投影。
 */
public class ProviderInfo extends ComponentInfo {
    public String authority;
    public String readPermission;
    public String writePermission;
    public PathPermission[] pathPermissions;
    public boolean grantUriPermissions;
    public boolean forceUriPermissions;
    public boolean multiprocess;
    public int initOrder;
    public boolean isSyncable;

    public ProviderInfo() {
    }

    public ProviderInfo(ProviderInfo orig) {
        super(orig);
        if (orig == null) return;
        authority = orig.authority;
        readPermission = orig.readPermission;
        writePermission = orig.writePermission;
        pathPermissions = orig.pathPermissions;
        grantUriPermissions = orig.grantUriPermissions;
        forceUriPermissions = orig.forceUriPermissions;
        multiprocess = orig.multiprocess;
        initOrder = orig.initOrder;
        isSyncable = orig.isSyncable;
    }

    public String getAuthority() {
        return authority;
    }
}
