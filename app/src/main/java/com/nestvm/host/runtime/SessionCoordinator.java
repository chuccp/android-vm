package com.nestvm.host.runtime;

import java.lang.ref.WeakReference;

/**
 * App-scoped session gateway holder. Activities attach or detach their surface;
 * MCP reads the gateway through HostApplication rather than an Activity field.
 */
public final class SessionCoordinator {
    private WeakReference<SessionGateway> gateway;

    public synchronized void attach(SessionGateway value) {
        gateway = new WeakReference<>(value);
    }

    public synchronized void detach(SessionGateway value) {
        SessionGateway current = gateway == null ? null : gateway.get();
        if (current == value) gateway = null;
    }

    public synchronized SessionGateway current() {
        return gateway == null ? null : gateway.get();
    }
}
