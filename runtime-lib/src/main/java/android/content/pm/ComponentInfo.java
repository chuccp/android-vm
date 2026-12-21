package android.content.pm;

/**
 * AOSP android.content.pm.ComponentInfo：组件级（进程/导出/启用/宿主应用）信息。
 */
public class ComponentInfo extends PackageItemInfo {
    public String processName;
    public ApplicationInfo applicationInfo;
    public boolean exported;
    public boolean enabled = true;

    public ComponentInfo() {
    }

    /** AOSP ComponentInfo.isEnabled()/setEnabled()。 */
    public boolean isEnabled() {
        return enabled;
    }

    public void setEnabled(boolean enabled) {
        this.enabled = enabled;
    }

    public ComponentInfo(ComponentInfo orig) {
        super(orig);
        if (orig == null) return;
        processName = orig.processName;
        applicationInfo = orig.applicationInfo;
        exported = orig.exported;
        enabled = orig.enabled;
    }
}
