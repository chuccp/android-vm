package com.nestvm.host.scene.model;

import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Map;

/** Immutable SCN1 v12 incremental scene patch. */
public final class ScenePatch {
    public int processId;
    public long snapshotId;
    public long frameToken;
    public int baseRevision;
    public int revision;
    public int viewportWidth;
    public int viewportHeight;
    public final int[] damage = new int[4];
    public final List<int[]> damageRects = new ArrayList<>();
    public final List<SceneLayer> layers = new ArrayList<>();
    public final List<SceneNode> nodes = new ArrayList<>();
    public final List<Integer> removedObjectIds = new ArrayList<>();
    public final List<SceneResource> resources = new ArrayList<>();
    public final List<Integer> releasedResourceIds = new ArrayList<>();
}
