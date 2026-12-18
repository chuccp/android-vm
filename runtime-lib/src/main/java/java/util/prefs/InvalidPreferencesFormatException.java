package java.util.prefs;

public class InvalidPreferencesFormatException extends Exception {
    public InvalidPreferencesFormatException(String message) { super(message); }
    public InvalidPreferencesFormatException(String message, Throwable cause) { super(message, cause); }
    public InvalidPreferencesFormatException(Throwable cause) { super(cause); }
}
