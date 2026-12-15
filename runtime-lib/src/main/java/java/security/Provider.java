package java.security;

/** Minimal provider descriptor used by the legacy TLS bootstrap. */
public abstract class Provider extends java.util.Properties {
    private static final long serialVersionUID = 1L;
    private final String name;

    protected Provider(String name, double version, String info) {
        this.name = name;
    }

    public String getName() {
        return name;
    }
}
