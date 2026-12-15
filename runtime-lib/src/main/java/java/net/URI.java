package java.net;

/** Minimal URI token; networking uses it mainly as a parsed proxy selector key. */
public class URI {
    private final String text;

    public URI(String text) {
        this.text = text == null ? "" : text;
    }

    public String getScheme() {
        int i = text.indexOf(':');
        return i > 0 ? text.substring(0, i) : null;
    }

    public String getHost() {
        return null;
    }

    public int getPort() {
        return -1;
    }

    public String getRawPath() {
        return null;
    }

    public String getPath() {
        return getRawPath();
    }

    public String getRawQuery() {
        return null;
    }

    public String getRawFragment() {
        return null;
    }

    @Override
    public String toString() {
        return text;
    }
}
