package android.content.pm;

import java.util.ArrayList;
import java.util.Collections;
import java.util.List;

public class ShortcutManager {
    public boolean isRateLimitingActive() { return false; }
    public int getMaxShortcutCountPerActivity() { return 5; }
    public int getRemainingCallCount() { return 10; }
    public List<ShortcutInfo> getDynamicShortcuts() { return Collections.emptyList(); }
    public List<ShortcutInfo> getManifestShortcuts() { return Collections.emptyList(); }
    public List<ShortcutInfo> getPinnedShortcuts() { return Collections.emptyList(); }
    public boolean setDynamicShortcuts(List<ShortcutInfo> shortcutInfoList) { return true; }
    public boolean addDynamicShortcuts(List<ShortcutInfo> shortcutInfoList) { return true; }
    public void removeDynamicShortcuts(List<String> shortcutIds) {}
    public void removeAllDynamicShortcuts() {}
    public void updateShortcuts(List<ShortcutInfo> shortcutInfoList) {}
    public void reportShortcutUsed(String shortcutId) {}
    public boolean isRequestPinShortcutSupported() { return false; }
}
