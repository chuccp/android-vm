package com.nestvm.host.scene.model;

/** One Scene layer (window/overlay group). */
public final class SceneLayer {
    public int layerId;
    public int windowId;
    public int rootId;
    public int kind;
    public int zOrder;
    public boolean modal;
    public int dimColor;
    public float dimAlpha;
    public int focusScope;
    public int outsideTapPolicy;
    public final int[] rootCardBounds = new int[4];
    public boolean visible = true;
    public float transitionProgress;
    public int flags;
}
