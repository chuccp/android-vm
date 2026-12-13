package java.text;

/** Guest 侧 java.text.ParseException（lib owner）。 */
public class ParseException extends Exception {

    private static final long serialVersionUID = 2703218443322787634L;

    public ParseException(String message, int errorOffset) {
        super(message);
    }
}
