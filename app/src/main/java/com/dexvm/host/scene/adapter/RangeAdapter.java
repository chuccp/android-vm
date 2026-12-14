package com.dexvm.host.scene.adapter;

import android.content.Context;
import android.widget.CalendarView;
import android.widget.DatePicker;
import android.widget.NumberPicker;
import android.widget.ProgressBar;
import android.widget.RatingBar;
import android.widget.SeekBar;

import com.dexvm.host.scene.controller.SceneRoutedEvent;
import com.dexvm.host.scene.model.SceneNode;
import com.dexvm.host.scene.model.SceneSemantics;

/** SeekBar/ProgressBar/RatingBar/NumberPicker/DatePicker/CalendarView adapter. */
public final class RangeAdapter implements HostWidgetAdapter {
    @Override
    public boolean supports(SceneNode node) {
        return node.renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW
                && node.semanticRole == SceneSemantics.SCENE_ROLE_RANGE;
    }

    @Override
    public ViewBinding create(Context context, SceneNode node) {
        android.view.View view;
        switch (node.platformWidget()) {
            case SceneSemantics.PLATFORM_WIDGET_SEEK_BAR:
                view = new SeekBar(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_RATING_BAR:
                view = new RatingBar(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_DATE_PICKER:
                view = new DatePicker(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_CALENDAR_VIEW:
                view = new CalendarView(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_NUMBER_PICKER:
                view = new NumberPicker(context);
                break;
            case SceneSemantics.PLATFORM_WIDGET_PROGRESS_BAR:
                ProgressBar bar = new ProgressBar(context, null,
                        android.R.attr.progressBarStyleHorizontal);
                bar.setMax(100);
                view = bar;
                break;
            default:
                view = new SeekBar(context);
        }
        ViewBinding binding = new ViewBinding(view, node);
        update(binding, node);
        return binding;
    }

    @Override
    public void update(ViewBinding binding, SceneNode node) {
        HostViewSupport.applyWidgetState(binding.view, node);
        HostViewSupport.applyBackground(binding.view, node);
        HostViewSupport.describeAccessibility(binding.view, node);
        binding.node = node;
    }

    @Override
    public void onInput(ViewBinding binding, SceneRoutedEvent event) {
    }

    @Override
    public void describeAccessibility(ViewBinding binding, SceneNode node) {
        HostViewSupport.describeAccessibility(binding.view, node);
    }

    @Override
    public void release(ViewBinding binding) {
    }
}
