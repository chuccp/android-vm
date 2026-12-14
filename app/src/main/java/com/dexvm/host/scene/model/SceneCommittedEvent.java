package com.dexvm.host.scene.model;

import java.util.Collections;
import java.util.List;

/** The single event published after an atomic Store commit. */
public final class SceneCommittedEvent {
    public final int revision;
    public final int generation;
    public final boolean full;
    public final SceneFrame frame;
    public final SceneFrame previous;
    public final List<int[]> damageRects;

    public SceneCommittedEvent(int revision, int generation, boolean full,
                               SceneFrame frame, SceneFrame previous,
                               List<int[]> damageRects) {
        this.revision = revision;
        this.generation = generation;
        this.full = full;
        this.frame = frame;
        this.previous = previous;
        this.damageRects = damageRects == null
                ? Collections.emptyList() : damageRects;
    }
}
