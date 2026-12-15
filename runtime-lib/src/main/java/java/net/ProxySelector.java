package java.net;

import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

public abstract class ProxySelector {
    private static ProxySelector sDefault = new ProxySelector() {
        @Override
        public List<Proxy> select(URI uri) {
            List<Proxy> list = new ArrayList<Proxy>();
            list.add(Proxy.NO_PROXY);
            return list;
        }

        @Override
        public void connectFailed(URI uri, SocketAddress address, IOException failure) {
        }
    };

    public static ProxySelector getDefault() {
        return sDefault;
    }

    public static void setDefault(ProxySelector selector) {
        if (selector == null) throw new IllegalArgumentException("selector == null");
        sDefault = selector;
    }

    public static ProxySelector of(InetSocketAddress... proxies) {
        return sDefault;
    }

    public abstract List<Proxy> select(URI uri);

    public abstract void connectFailed(URI uri, SocketAddress address, IOException failure);
}
