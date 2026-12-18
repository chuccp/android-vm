package android.view.textservice;

/**
 * Guest 侧 android.view.textservice.TextServicesManager（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class TextServicesManager {

    public TextServicesManager() {
    }

    public android.view.textservice.SpellCheckerSession newSpellCheckerSession(android.os.Bundle a0, java.util.Locale a1, android.view.textservice.SpellCheckerSession.SpellCheckerSessionListener a2, boolean a3) {
        return null;
    }

    public android.view.textservice.SpellCheckerSession newSpellCheckerSession(android.view.textservice.SpellCheckerSession.SpellCheckerSessionParams a0, java.util.concurrent.Executor a1, android.view.textservice.SpellCheckerSession.SpellCheckerSessionListener a2) {
        return null;
    }

    public java.util.List getEnabledSpellCheckerInfos() {
        return null;
    }

    public android.view.textservice.SpellCheckerInfo getCurrentSpellCheckerInfo() {
        return null;
    }

    public boolean isSpellCheckerEnabled() {
        return false;
    }
}
