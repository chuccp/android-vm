package com.dexvm.host.runtime;

import java.lang.ref.WeakReference;

/**
 * App-scoped session gateway holder. Activities attach or detach their surface;
 * MCP reads the gateway through HostApplication rather than an Activity field.
 */
public final class GuestSessionCoordinator {
    private WeakReference<GuestSessionGateway> gateway;

    public synchronized void attach(GuestSessionGateway value) {
        gateway = new WeakReference<>(value);
    }

    public synchronized void detach(GuestSessionGateway value) {
        GuestSessionGateway current = gateway == null ? null : gateway.get();
        if (current == value) gateway = null;
    }

    public synchronized GuestSessionGateway current() {
        return gateway == null ? null : gateway.get();
    }
}
