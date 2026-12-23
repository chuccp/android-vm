package com.nestvm.host.scene.diagnostics;

import com.nestvm.host.scene.model.SceneCommittedEvent;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.List;

/** Bounded Scene runtime counters and timings (no per-node logs unless probed). */
public final class SceneDiagnostics {
    public static final class Snapshot {
        public int revision;
        public boolean full;
        public int nodes;
        public int layers;
        public int resources;
        public int damageRects;
        public int canvasBands;
        public int surfaceProxies;
        public boolean interleaved;
        public int adapterCreates;
        public int adapterUpdates;
        public int adapterReleases;
        public int renderReuses;
        public long decodeNanos;
        public long storeNanos;
        public long updateNanos;
        public long lastInputToGuestNanos;
        public int protocolErrors;
        public int adapterMissing;
        public final List<String> recentErrors = new ArrayList<>();

        @Override
        public String toString() {
            return "revision=" + revision
                    + " kind=" + (full ? "FULL" : "PATCH")
                    + " nodes=" + nodes + " layers=" + layers
                    + " resources=" + resources + " damage=" + damageRects
                    + " bands=" + canvasBands + " proxies=" + surfaceProxies
                    + " interleaved=" + interleaved
                    + " adapterCreate=" + adapterCreates
                    + " adapterUpdate=" + adapterUpdates
                    + " adapterRelease=" + adapterReleases
                    + " renderReuse=" + renderReuses
                    + " decodeUs=" + decodeNanos / 1000
                    + " storeUs=" + storeNanos / 1000
                    + " updateUs=" + updateNanos / 1000
                    + " inputToGuestUs=" + lastInputToGuestNanos / 1000
                    + " protocolErrors=" + protocolErrors
                    + " adapterMissing=" + adapterMissing;
        }
    }

    private int revision;
    private boolean full;
    private int nodes;
    private int layers;
    private int resources;
    private int damageRects;
    private int canvasBands;
    private int surfaceProxies;
    private boolean interleaved;
    private int adapterCreates;
    private int adapterUpdates;
    private int adapterReleases;
    private int renderReuses;
    private long decodeNanos;
    private long storeNanos;
    private long updateNanos;
    private long lastInputToGuestNanos;
    private int protocolErrors;
    private int adapterMissing;
    private boolean probeEnabled;
    private final ArrayDeque<String> recentErrors = new ArrayDeque<>(16);

    public void setProbeEnabled(boolean enabled) {
        probeEnabled = enabled;
    }

    public boolean probeEnabled() {
        return probeEnabled;
    }

    public void recordDecoded(byte[] envelope, long nanos) {
        decodeNanos = nanos;
        if (envelope == null) {
            recordProtocolError("null scene envelope");
        }
    }

    public void recordProtocolError(String message) {
        protocolErrors++;
        rememberError("protocol: " + message);
    }

    public void recordCommit(SceneCommittedEvent event, long storeNanosValue) {
        if (event == null) {
            recordProtocolError("scene commit rejected");
            return;
        }
        revision = event.revision;
        full = event.full;
        nodes = event.frame.nodes.size();
        layers = event.frame.layers.size();
        resources = event.frame.resources.size();
        damageRects = event.damageRects.size();
        storeNanos = storeNanosValue;
    }

    public void recordUpdate(long nanos) {
        updateNanos = nanos;
    }

    public void recordBands(int bands, int proxies, boolean isInterleaved) {
        canvasBands = bands;
        surfaceProxies = proxies;
        interleaved = isInterleaved;
    }

    public void adapterCreated() { adapterCreates++; }
    public void adapterUpdated() { adapterUpdates++; }
    public void adapterReleased() { adapterReleases++; }
    public void recordRenderOrderReuse() { renderReuses++; }

    /** Total proxy create/release events; changes when host Views are replaced. */
    public int adapterLifetimeMutations() {
        return adapterCreates + adapterReleases;
    }

    public void recordInputToGuest(long nanos) {
        lastInputToGuestNanos = nanos;
    }

    public void recordAdapterMissing(SceneNode node) {
        adapterMissing++;
        rememberError("adapter missing: "
                + (node == null ? "null" : "objectId=" + node.objectId
                + " role=" + SceneSemantics.semanticRoleName(node.semanticRole)
                + " path=" + SceneSemantics.renderPathName(node.renderPath)));
    }

    public void recordNodeError(SceneNode node, String message) {
        if (node != null) node.adapterError = message;
        rememberError("node " + (node == null ? "null" : node.objectId)
                + ": " + message);
    }

    private void rememberError(String message) {
        if (recentErrors.size() >= 16) recentErrors.removeFirst();
        recentErrors.addLast(message);
        if (probeEnabled) {
            android.util.Log.w("NestVmScene", "scene diagnostic: " + message);
        }
    }

    public Snapshot snapshot() {
        Snapshot snapshot = new Snapshot();
        snapshot.revision = revision;
        snapshot.full = full;
        snapshot.nodes = nodes;
        snapshot.layers = layers;
        snapshot.resources = resources;
        snapshot.damageRects = damageRects;
        snapshot.canvasBands = canvasBands;
        snapshot.surfaceProxies = surfaceProxies;
        snapshot.interleaved = interleaved;
        snapshot.adapterCreates = adapterCreates;
        snapshot.adapterUpdates = adapterUpdates;
        snapshot.adapterReleases = adapterReleases;
        snapshot.renderReuses = renderReuses;
        snapshot.decodeNanos = decodeNanos;
        snapshot.storeNanos = storeNanos;
        snapshot.updateNanos = updateNanos;
        snapshot.lastInputToGuestNanos = lastInputToGuestNanos;
        snapshot.protocolErrors = protocolErrors;
        snapshot.adapterMissing = adapterMissing;
        snapshot.recentErrors.addAll(recentErrors);
        return snapshot;
    }
}
