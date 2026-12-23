package com.nestvm.host.scene.controller;

/** One host input event that has been routed by the single InputRouter. */
public final class SceneRoutedEvent {
    public static final int TYPE_CLICK = 1;
    public static final int TYPE_LONG_CLICK = 2;
    public static final int TYPE_FOCUS = 3;
    public static final int TYPE_TEXT = 4;
    public static final int TYPE_SELECTION = 5;
    public static final int TYPE_EDITOR_ACTION = 6;
    public static final int TYPE_CHECKED = 7;
    public static final int TYPE_RANGE = 8;
    public static final int TYPE_ADAPTER_SELECTION = 9;
    public static final int TYPE_DRAWER_OPEN = 10;
    public static final int TYPE_POPUP_ACTION = 11;
    public static final int TYPE_ACCESSIBILITY_ACTION = 12;
    public static final int TYPE_VIEWPORT = 13;
    public static final int TYPE_CANCEL = 14;

    public final int type;
    public final int objectId;
    public final float x;
    public final float y;
    public final int arg0;
    public final String text;

    public SceneRoutedEvent(int type, int objectId, float x, float y,
                            int arg0, String text) {
        this.type = type;
        this.objectId = objectId;
        this.x = x;
        this.y = y;
        this.arg0 = arg0;
        this.text = text;
    }
}
