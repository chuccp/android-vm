package com.nestvm.host.scene.controller;

import com.nestvm.host.scene.model.SceneNode;

/** Host-side Material press feedback for Canvas rows that have no native View. */
public interface PressFeedbackHost {
    void startPressRipple(SceneNode node, float x, float y);

    void endPressRipple();
}
