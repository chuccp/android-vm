package android.net;

import java.net.InetAddress;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.List;

/**
 * Minimal AOSP android.net.LinkProperties DTO used by the VM's connectivity
 * callbacks and image/connectivity libraries.
 */
public class LinkProperties {

    private final List<InetAddress> mDnsServers = new ArrayList<InetAddress>();

    public LinkProperties() {
    }

    public String getInterfaceName() {
        return null;
    }

    /** AOSP API 21+：当前链接的 HTTP 代理（无代理返回 null）。 */
    public android.net.ProxyInfo getHttpProxy() {
        return null;
    }

    /** AOSP API 30+：IPv4/IPv6 是否已配置（连通性检查辅助）。 */
    public boolean isIpv4Provisioned() {
        return true;
    }

    public boolean isIpv6Provisioned() {
        return true;
    }

    public List<LinkAddress> getLinkAddresses() {
        return Collections.emptyList();
    }

    public List<RouteInfo> getRoutes() {
        return Collections.emptyList();
    }

    public List<RouteInfo> getAllRoutes() {
        return Collections.emptyList();
    }

    public String getDomains() {
        return null;
    }

    /** AOSP LinkProperties.getDnsServers()：返回当前链接的 DNS 服务器地址。 */
    public List<InetAddress> getDnsServers() {
        return Collections.unmodifiableList(new ArrayList<InetAddress>(mDnsServers));
    }

    public void setDnsServers(Collection<InetAddress> servers) {
        mDnsServers.clear();
        if (servers != null) {
            for (InetAddress server : servers) {
                if (server != null) mDnsServers.add(server);
            }
        }
    }

    public void addDnsServer(InetAddress server) {
        if (server != null) mDnsServers.add(server);
    }
}
