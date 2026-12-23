package com.nestvm.host.scene.model;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Immutable full scene baseline. The store owns the current instance. */
public final class SceneFrame {
    public int processId;
    public long snapshotId;
    public long frameToken;
    public int revision;
    public int viewportWidth;
    public int viewportHeight;
    public final List<SceneLayer> layers = new ArrayList<>();
    public final List<SceneNode> nodes = new ArrayList<>();
    public final Map<Integer, SceneResource> resources = new HashMap<>();
}
