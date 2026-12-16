package javax.xml.parsers;

public class FactoryConfigurationError extends Error {
    private final Exception exception;
    public FactoryConfigurationError() { this((Exception) null, null); }
    public FactoryConfigurationError(String msg) { super(msg); this.exception = null; }
    public FactoryConfigurationError(Exception e) { this(e, e == null ? null : e.getMessage()); }
    public FactoryConfigurationError(Exception e, String msg) { super(msg); this.exception = e; }
    public FactoryConfigurationError(Throwable e) { super(e == null ? null : e.getMessage()); this.exception = e instanceof Exception ? (Exception) e : null; }
    public Exception getException() { return exception; }
    public Throwable getCause() { return exception; }
    public String getMessage() { return super.getMessage(); }
}
