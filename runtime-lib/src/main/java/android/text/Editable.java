package android.text;

/**
 * Guest 侧 android.text.Editable（lib owner）。
 *
 * <p>TextWatcher 的 afterTextChanged 以它为参数类型；缺定义会让实现该接口的
 * 合成 lambda 在 DefineClass 阶段失败。
 */
public interface Editable extends Spannable, CharSequence {

    Editable replace(int st, int en, CharSequence text);

    Editable insert(int where, CharSequence text);

    Editable delete(int st, int en);

    Editable append(CharSequence text);

    void clear();

    public class Factory {


        public Factory() {
        }

        public static android.text.Editable.Factory getInstance() {
            return null;
        }

        public android.text.Editable newEditable(java.lang.CharSequence a0) {
            return null;
        }
    }
}
