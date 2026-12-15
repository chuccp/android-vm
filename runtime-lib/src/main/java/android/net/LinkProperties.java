package android.net;

/**
 * Minimal AOSP android.net.LinkProperties DTO used by the VM's connectivity
 * callbacks and image/connectivity libraries.
 */
public class LinkProperties {

    public LinkProperties() {
    }

    public String getInterfaceName() {
        return null;
    }

    public String getDomains() {
        return null;
    }
}
