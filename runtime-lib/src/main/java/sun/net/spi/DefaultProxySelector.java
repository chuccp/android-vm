package sun.net.spi;

import java.io.IOException;
import java.net.InetSocketAddress;
import java.net.Proxy;
import java.net.ProxySelector;
import java.net.SocketAddress;
import java.net.URI;
import java.util.ArrayList;
import java.util.List;

/**
 * Minimal default ProxySelector used by the guest JDK socket stack.
 *
 * <p>The VM does not expose platform proxy configuration; direct connections
 * are always selected.
 */
public class DefaultProxySelector extends ProxySelector {
    private static final List<Proxy> NO_PROXY = new ArrayList<Proxy>();

    static {
        NO_PROXY.add(Proxy.NO_PROXY);
    }

    public DefaultProxySelector() {
    }

    public static int socksProxyVersion() {
        return 5;
    }

    @Override
    public List<Proxy> select(URI uri) {
        return NO_PROXY;
    }

    @Override
    public void connectFailed(URI uri, SocketAddress sa, IOException ioe) {
    }
}
