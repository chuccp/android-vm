package android.net;

import java.net.InetAddress;
import java.util.ArrayList;
import java.util.List;

/** Link-layer snapshot associated with a guest Network. */
public final class LinkProperties {
    public LinkProperties() {
    }

    public String getInterfaceName() {
        return "wlan0";
    }

    public List<LinkAddress> getLinkAddresses() {
        return new ArrayList<>();
    }

    public List<RouteInfo> getRoutes() {
        return new ArrayList<>();
    }

    public List<InetAddress> getDnsServers() {
        return new ArrayList<>();
    }

    public ProxyInfo getHttpProxy() {
        return null;
    }

    @Override
    public String toString() {
        return "LinkProperties{wlan0}";
    }
}
