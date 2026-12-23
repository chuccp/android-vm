package com.nestvm.host.scene.adapter;

import android.content.Context;

import com.nestvm.host.scene.controller.SceneRoutedEvent;
import com.nestvm.host.scene.model.SceneNode;

/** Unified host widget adapter contract. Class names never participate. */
public interface HostWidgetAdapter {
    boolean supports(SceneNode node);

    ViewBinding create(Context context, SceneNode node);

    void update(ViewBinding binding, SceneNode node);

    void onInput(ViewBinding binding, SceneRoutedEvent event);

    void describeAccessibility(ViewBinding binding, SceneNode node);

    void release(ViewBinding binding);
}
