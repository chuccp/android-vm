package android.app;

/**
 * Guest 侧 android.app.VoiceInteractor（AOSP 公开面补齐）。
 *
 * <p>能力边界：仅承载 AOSP 公开签名（含嵌套类型），方法体为默认返回；
 * 无对应后端时不伪造数据。
 */
public final class VoiceInteractor {

    public VoiceInteractor() {
    }

    public boolean submitRequest(android.app.VoiceInteractor.Request a0) {
        return false;
    }

    public boolean submitRequest(android.app.VoiceInteractor.Request a0, java.lang.String a1) {
        return false;
    }

    public android.app.VoiceInteractor.Request[] getActiveRequests() {
        return null;
    }

    public android.app.VoiceInteractor.Request getActiveRequest(java.lang.String a0) {
        return null;
    }

    public boolean[] supportsCommands(java.lang.String[] a0) {
        return null;
    }

    public boolean isDestroyed() {
        return false;
    }

    public boolean registerOnDestroyedCallback(java.util.concurrent.Executor a0, java.lang.Runnable a1) {
        return false;
    }

    public boolean unregisterOnDestroyedCallback(java.lang.Runnable a0) {
        return false;
    }

    public void notifyDirectActionsChanged() {
    }

    public java.lang.String getPackageName() {
        return null;
    }

    public class AbortVoiceRequest extends android.app.VoiceInteractor.Request {

        public AbortVoiceRequest() {
        }

        public AbortVoiceRequest(android.app.VoiceInteractor.Prompt a0, android.os.Bundle a1) {
        }

        public void onAbortResult(android.os.Bundle a0) {
        }
    }

    public class CommandRequest extends android.app.VoiceInteractor.Request {

        public CommandRequest() {
        }

        public CommandRequest(java.lang.String a0, android.os.Bundle a1) {
        }

        public void onCommandResult(boolean a0, android.os.Bundle a1) {
        }
    }

    public class CompleteVoiceRequest extends android.app.VoiceInteractor.Request {

        public CompleteVoiceRequest() {
        }

        public CompleteVoiceRequest(android.app.VoiceInteractor.Prompt a0, android.os.Bundle a1) {
        }

        public void onCompleteResult(android.os.Bundle a0) {
        }
    }

    public class ConfirmationRequest extends android.app.VoiceInteractor.Request {

        public ConfirmationRequest() {
        }

        public ConfirmationRequest(android.app.VoiceInteractor.Prompt a0, android.os.Bundle a1) {
        }

        public void onConfirmationResult(boolean a0, android.os.Bundle a1) {
        }
    }

    public class PickOptionRequest extends android.app.VoiceInteractor.Request {

        public PickOptionRequest() {
        }

        public PickOptionRequest(android.app.VoiceInteractor.Prompt a0, android.app.VoiceInteractor.PickOptionRequest.Option[] a1, android.os.Bundle a2) {
        }

        public void onPickOptionResult(boolean a0, android.app.VoiceInteractor.PickOptionRequest.Option[] a1, android.os.Bundle a2) {
        }

        public final class Option implements android.os.Parcelable {

            public static final android.os.Parcelable.Creator CREATOR = null;

            public Option() {
            }

            public Option(java.lang.CharSequence a0, int a1) {
            }

            public android.app.VoiceInteractor.PickOptionRequest.Option addSynonym(java.lang.CharSequence a0) {
                return null;
            }

            public java.lang.CharSequence getLabel() {
                return null;
            }

            public int getIndex() {
                return 0;
            }

            public int countSynonyms() {
                return 0;
            }

            public java.lang.CharSequence getSynonymAt(int a0) {
                return null;
            }

            public void setExtras(android.os.Bundle a0) {
            }

            public android.os.Bundle getExtras() {
                return null;
            }

            public int describeContents() {
                return 0;
            }

            public void writeToParcel(android.os.Parcel a0, int a1) {
            }
        }
    }

    public class Prompt implements android.os.Parcelable {

        public static final android.os.Parcelable.Creator CREATOR = null;

        public Prompt() {
        }

        public Prompt(java.lang.CharSequence[] a0, java.lang.CharSequence a1) {
        }

        public Prompt(java.lang.CharSequence a0) {
        }

        public java.lang.CharSequence getVoicePromptAt(int a0) {
            return null;
        }

        public int countVoicePrompts() {
            return 0;
        }

        public java.lang.CharSequence getVisualPrompt() {
            return null;
        }

        public java.lang.String toString() {
            return null;
        }

        public int describeContents() {
            return 0;
        }

        public void writeToParcel(android.os.Parcel a0, int a1) {
        }
    }

    public class Request {

        public Request() {
        }

        public java.lang.String getName() {
            return null;
        }

        public void cancel() {
        }

        public android.content.Context getContext() {
            return null;
        }

        public android.app.Activity getActivity() {
            return null;
        }

        public void onCancel() {
        }

        public void onAttached(android.app.Activity a0) {
        }

        public void onDetached() {
        }

        public java.lang.String toString() {
            return null;
        }
    }
}
