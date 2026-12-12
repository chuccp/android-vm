package java.lang;

/** Guest 侧 java.lang.NumberFormatException（lib owner）：包装类解析失败的诊断面。 */
public class NumberFormatException extends IllegalArgumentException {

    private static final long serialVersionUID = -2848938806368998894L;

    public NumberFormatException() {
        super();
    }

    public NumberFormatException(String s) {
        super(s);
    }
}
