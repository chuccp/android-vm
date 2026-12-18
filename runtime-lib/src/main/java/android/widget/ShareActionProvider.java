package android.widget;

/**
 * Guest 侧 android.widget.ShareActionProvider（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public class ShareActionProvider extends android.view.ActionProvider {

    public static final java.lang.String DEFAULT_SHARE_HISTORY_FILE_NAME = "share_history.xml";

    public ShareActionProvider(android.content.Context a0) {
    }

    public void setOnShareTargetSelectedListener(android.widget.ShareActionProvider.OnShareTargetSelectedListener a0) {
    }

    public android.view.View onCreateActionView() {
        return null;
    }

    public boolean hasSubMenu() {
        return false;
    }

    public void onPrepareSubMenu(android.view.SubMenu a0) {
    }

    public void setShareHistoryFileName(java.lang.String a0) {
    }

    public void setShareIntent(android.content.Intent a0) {
    }

    public interface OnShareTargetSelectedListener {

        default boolean onShareTargetSelected(android.widget.ShareActionProvider a0, android.content.Intent a1) {
            return false;
        }
    }
}
