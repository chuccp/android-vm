package android.content.pm;

import android.content.Intent;
import android.graphics.drawable.Drawable;
import android.os.UserHandle;

import java.util.Collections;
import java.util.List;

/**
 * android.content.pm.CrossProfileApps（AOSP 公开面补齐）。
 *
 * <p>Guest 单用户环境没有托管资料/工作资料，按无跨资料配置的 AOSP 语义返回：
 * 目标资料列表为空、跨资料交互能力为关闭，申请入口返回系统设置 Intent。
 */
public class CrossProfileApps {
    public static final String ACTION_REQUEST_INTERACT_ACROSS_PROFILES =
            "android.content.pm.action.REQUEST_INTERACT_ACROSS_PROFILES";

    private static final CrossProfileApps sInstance = new CrossProfileApps();

    CrossProfileApps() {
    }

    public static CrossProfileApps getInstance() {
        return sInstance;
    }

    public List<UserHandle> getTargetUserProfiles() {
        return Collections.emptyList();
    }

    public boolean isManagedProfile() {
        return false;
    }

    public boolean canInteractAcrossProfiles() {
        return false;
    }

    public boolean canConfigureInteractAcrossProfiles() {
        return false;
    }

    public Intent createRequestInteractAcrossProfilesIntent() {
        Intent intent = new Intent(ACTION_REQUEST_INTERACT_ACROSS_PROFILES);
        return intent;
    }

    public void requestInteractAcrossProfiles() {
    }

    public void startMainActivity(UserHandle targetUser) {
    }

    public void startActivity(UserHandle targetUser, Intent intent) {
    }

    public boolean canCrossProfileAppToOtherUser(UserHandle userHandle, String packageName) {
        return false;
    }

    public void addActiveProfile(UserHandle profile) {
    }

    public void removeActiveProfile(UserHandle profile) {
    }

    public List<UserHandle> getStartedUserProfileActivities() {
        return Collections.emptyList();
    }

    public CharSequence getProfileSwitchingLabel(UserHandle userHandle) {
        return "";
    }

    public Drawable getProfileSwitchingIconDrawable(UserHandle userHandle) {
        return null;
    }

    public boolean canRequestInteractAcrossProfiles() {
        return false;
    }
}
