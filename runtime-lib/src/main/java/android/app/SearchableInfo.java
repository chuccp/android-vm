package android.app;

/**
 * Guest 侧 android.app.SearchableInfo（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class SearchableInfo implements android.os.Parcelable {

    public static final android.os.Parcelable.Creator CREATOR = null;

    public SearchableInfo() {
    }

    public java.lang.String getSuggestAuthority() {
        return null;
    }

    public java.lang.String getSuggestPackage() {
        return null;
    }

    public android.content.ComponentName getSearchActivity() {
        return null;
    }

    public boolean shouldRewriteQueryFromData() {
        return false;
    }

    public boolean shouldRewriteQueryFromText() {
        return false;
    }

    public int getSettingsDescriptionId() {
        return 0;
    }

    public java.lang.String getSuggestPath() {
        return null;
    }

    public java.lang.String getSuggestSelection() {
        return null;
    }

    public java.lang.String getSuggestIntentAction() {
        return null;
    }

    public java.lang.String getSuggestIntentData() {
        return null;
    }

    public int getSuggestThreshold() {
        return 0;
    }

    public int getHintId() {
        return 0;
    }

    public boolean getVoiceSearchEnabled() {
        return false;
    }

    public boolean getVoiceSearchLaunchWebSearch() {
        return false;
    }

    public boolean getVoiceSearchLaunchRecognizer() {
        return false;
    }

    public int getVoiceLanguageModeId() {
        return 0;
    }

    public int getVoicePromptTextId() {
        return 0;
    }

    public int getVoiceLanguageId() {
        return 0;
    }

    public int getVoiceMaxResults() {
        return 0;
    }

    public int getInputType() {
        return 0;
    }

    public int getImeOptions() {
        return 0;
    }

    public boolean shouldIncludeInGlobalSearch() {
        return false;
    }

    public boolean queryAfterZeroResults() {
        return false;
    }

    public boolean autoUrlDetect() {
        return false;
    }

    public int describeContents() {
        return 0;
    }

    public void writeToParcel(android.os.Parcel a0, int a1) {
    }
}
