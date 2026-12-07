package com.dexvm.host;

import java.lang.ref.WeakReference;

/**
 * App-scoped session gateway holder. Activities attach or detach their surface;
 * MCP reads the gateway through HostApplication rather than an Activity field.
 */
final class GuestSessionCoordinator {
    private WeakReference<GuestSessionGateway> gateway;

    synchronized void attach(GuestSessionGateway value) {
        gateway = new WeakReference<>(value);
    }

    synchronized void detach(GuestSessionGateway value) {
        GuestSessionGateway current = gateway == null ? null : gateway.get();
        if (current == value) gateway = null;
    }

    synchronized GuestSessionGateway current() {
        return gateway == null ? null : gateway.get();
    }
}
