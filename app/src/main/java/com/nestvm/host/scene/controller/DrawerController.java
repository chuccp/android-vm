package com.nestvm.host.scene.controller;

import android.os.SystemClock;

import com.nestvm.host.NativeBridge;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.model.SceneNode;

/**
 * Host-driven DrawerLayout presentation: edge drag follows the finger at
 * vsync, release settles with velocity, and the guest DrawerLayout receives
 * only the final open/closed state (no guest-side animated layout churn).
 */
public final class DrawerController {
    public interface Listener {
        void onDrawerPresentationChanged();
        void postFrame(Runnable runnable);
    }

    private static final int BASE_SETTLE_MS = 250;

    private final SceneGeometry geometry;
    private final OverlayController overlay;
    private final Listener listener;

    private boolean dragging;
    private boolean animating;
    private boolean waitingForGuest;
    private boolean animTargetOpen;
    private float overrideProgress = -1f;
    private int overrideNodeId;
    private float animStartProgress;
    private float animTargetProgress;
    private long animStartUptime;
    private int animDurationMs;
    private long waitingSinceUptime;

    private final Runnable animStep = new Runnable() {
        @Override
        public void run() {
            if (!animating) return;
            long elapsed = Math.max(0L, SystemClock.uptimeMillis() - animStartUptime);
            float raw = animDurationMs <= 0 ? 1f
                    : Math.min(1f, elapsed / (float) animDurationMs);
            float eased = viscousFluid(raw);
            overrideProgress = animStartProgress
                    + (animTargetProgress - animStartProgress) * eased;
            applyOverride();
            listener.onDrawerPresentationChanged();
            if (raw < 1f) {
                listener.postFrame(this);
                return;
            }
            animating = false;
            overrideProgress = animTargetProgress;
            applyOverride();
            if (guestMatches(animTargetOpen)) {
                clearPresentation();
                listener.onDrawerPresentationChanged();
            } else {
                waitingForGuest = true;
                waitingSinceUptime = SystemClock.uptimeMillis();
                listener.postFrame(waitGuestStep);
            }
        }
    };

    private final Runnable waitGuestStep = new Runnable() {
        @Override
        public void run() {
            if (!waitingForGuest) return;
            if (guestMatches(animTargetOpen)
                    || SystemClock.uptimeMillis() - waitingSinceUptime > 600L) {
                waitingForGuest = false;
                clearPresentation();
                listener.onDrawerPresentationChanged();
            } else {
                listener.postFrame(this);
            }
        }
    };

    public DrawerController(SceneGeometry geometry,
                            OverlayController overlay, Listener listener) {
        this.geometry = geometry;
        this.overlay = overlay;
        this.listener = listener;
    }

    public boolean isDragging() {
        return dragging;
    }

    public boolean hasActivePresentation() {
        return overrideProgress >= 0f;
    }

    /** Current visual progress 0..1, including in-flight host animation. */
    public float currentProgress() {
        if (overrideProgress >= 0f) return overrideProgress;
        SceneNode surface = overlay.drawerSurfaceNode();
        return surface == null ? 0f : geometry.drawerProgress(surface);
    }

    public float beginDrag(boolean opening) {
        SceneNode surface = overlay.drawerSurfaceNode();
        float start = surface == null ? 0f : geometry.drawerProgress(surface);
        if (surface != null && surface.drawerOpen && start <= 0f) start = 1f;
        if (surface == null && opening) {
            // First edge drag before the drawer node exists: ask the guest for
            // the open layout state, then keep it visually pinned at 0 until
            // the host drag moves it.
            syncGuest(true);
            start = 0f;
        }
        stopAnimations();
        dragging = true;
        overrideProgress = clamp01(start);
        applyOverride();
        listener.onDrawerPresentationChanged();
        return overrideProgress;
    }

    public void dragTo(float progress) {
        if (!dragging) return;
        float next = clamp01(progress);
        if (Math.abs(next - overrideProgress) < 0.0005f) return;
        overrideProgress = next;
        applyOverride();
        listener.onDrawerPresentationChanged();
    }

    /** Release an active drag and settle to the nearest/speed-selected state. */
    public void settle(boolean open, float velocityPxPerSec) {
        if (!dragging && overrideProgress < 0f) {
            animateTo(open, velocityPxPerSec);
            return;
        }
        dragging = false;
        syncGuest(open);
        startAnimation(open, velocityPxPerSec);
    }

    /** Animate from the current visual state (nav icon, scrim tap, menu click). */
    public void animateTo(boolean open, float velocityPxPerSec) {
        SceneNode surface = overlay.drawerSurfaceNode();
        if (surface == null) {
            if (overrideProgress < 0f) overrideProgress = open ? 0f : 1f;
            dragging = false;
            syncGuest(open);
            startAnimation(open, velocityPxPerSec);
            return;
        }
        float current = overrideProgress >= 0f
                ? overrideProgress : geometry.drawerProgress(surface);
        if (!dragging && !animating && Math.abs(current - (open ? 1f : 0f)) < 0.001f) {
            syncGuest(open);
            overrideProgress = -1f;
            applyOverride();
            listener.onDrawerPresentationChanged();
            return;
        }
        dragging = false;
        overrideProgress = clamp01(current);
        applyOverride();
        syncGuest(open);
        startAnimation(open, velocityPxPerSec);
    }

    private void startAnimation(boolean open, float velocityPxPerSec) {
        stopAnimations();
        SceneNode surface = overlay.drawerSurfaceNode();
        if (surface == null) {
            // State was synced; presentation will be reconciled when the node
            // arrives. Keep an explicit target so the next commit can animate.
            animTargetOpen = open;
            animStartProgress = overrideProgress < 0f ? (open ? 0f : 1f) : overrideProgress;
            animTargetProgress = open ? 1f : 0f;
            animating = true;
            animStartUptime = SystemClock.uptimeMillis();
            animDurationMs = BASE_SETTLE_MS;
            listener.postFrame(animStep);
            return;
        }
        animStartProgress = overrideProgress >= 0f
                ? overrideProgress : geometry.drawerProgress(surface);
        animTargetProgress = open ? 1f : 0f;
        animTargetOpen = open;
        float distance = Math.abs(animTargetProgress - animStartProgress);
        int duration = Math.max(120, Math.round(BASE_SETTLE_MS * Math.max(0.18f, distance)));
        if (Math.abs(velocityPxPerSec) > 120f) {
            float width = Math.max(1f, geometry.width(surface));
            int byVelocity = Math.round(distance * width
                    / Math.abs(velocityPxPerSec) * 1000f);
            duration = Math.max(100, Math.min(280, byVelocity));
        }
        animDurationMs = duration;
        animStartUptime = SystemClock.uptimeMillis();
        animating = true;
        overrideProgress = clamp01(animStartProgress);
        applyOverride();
        listener.onDrawerPresentationChanged();
        listener.postFrame(animStep);
    }

    /** Refresh override binding after SceneStore commits a new frame. */
    public void onSceneCommitted() {
        if (overrideProgress >= 0f) {
            applyOverride();
            if (animating && overrideNodeId == 0) {
                SceneNode surface = overlay.drawerSurfaceNode();
                if (surface != null) {
                    animStartProgress = overrideProgress;
                    overrideProgress = clamp01(overrideProgress);
                    applyOverride();
                }
            }
        }
        if (waitingForGuest && guestMatches(animTargetOpen)) {
            waitingForGuest = false;
            clearPresentation();
        }
    }

    public void clear() {
        overrideNodeId = 0;
        overrideProgress = -1f;
        dragging = false;
        animating = false;
        waitingForGuest = false;
        geometry.clearDrawerProgressOverride(0);
        geometry.invalidate();
    }

    private void applyOverride() {
        SceneNode surface = overlay.drawerSurfaceNode();
        if (overrideProgress < 0f || surface == null) {
            if (overrideNodeId != 0) {
                geometry.clearDrawerProgressOverride(overrideNodeId);
                overrideNodeId = 0;
                geometry.invalidate();
            }
            return;
        }
        if (overrideNodeId != 0 && overrideNodeId != surface.objectId) {
            geometry.clearDrawerProgressOverride(overrideNodeId);
        }
        overrideNodeId = surface.objectId;
        geometry.setDrawerProgressOverride(overrideNodeId, overrideProgress);
        geometry.invalidate();
    }

    private void clearPresentation() {
        if (overrideNodeId != 0) {
            geometry.clearDrawerProgressOverride(overrideNodeId);
            geometry.invalidate();
        }
        geometry.clearDrawerProgressOverride(0);
        overrideNodeId = 0;
        overrideProgress = -1f;
        dragging = false;
        animating = false;
        waitingForGuest = false;
    }

    private void stopAnimations() {
        animating = false;
        waitingForGuest = false;
    }

    private boolean guestMatches(boolean open) {
        SceneNode surface = overlay.drawerSurfaceNode();
        if (surface == null) return false;
        if (open) {
            return surface.drawerOpen && surface.drawerProgress >= 0.999f;
        }
        // An in-flight guest DrawerLayout animation can still be at a small
        // positive progress after the host close completes. Clearing the
        // override too early reveals that partial progress as a brief drawer
        // peek ("bounce back"). Wait for the guest's final closed state.
        return !surface.drawerOpen && surface.drawerProgress <= 0.002f;
    }

    private void syncGuest(boolean open) {
        int hostId = overlay.drawerObjectId();
        if (hostId == 0) {
            SceneNode surface = overlay.drawerSurfaceNode();
            hostId = surface == null ? 0 : surface.parentId;
        }
        if (hostId != 0) {
            NativeBridge.nativeDispatchViewDrawer(hostId, open);
        }
    }

    /** AOSP Scroller default viscous-fluid easing. */
    private static float viscousFluid(float x) {
        x *= 8f;
        if (x < 1f) {
            x -= 1f - (float) Math.exp(-x);
        } else {
            x = 0.36787944117f
                    + (1f - (float) Math.exp(1f - x)) * 0.6321205588f;
        }
        return x;
    }

    private static float clamp01(float value) {
        return Math.max(0f, Math.min(1f, value));
    }
}
