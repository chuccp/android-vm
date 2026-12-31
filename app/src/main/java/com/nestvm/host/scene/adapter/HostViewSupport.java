package com.nestvm.host.scene.adapter;

import android.graphics.Typeface;
import android.text.TextPaint;
import android.util.TypedValue;
import android.view.View;
import android.widget.CheckedTextView;
import android.widget.CompoundButton;
import android.widget.EditText;
import android.widget.ProgressBar;
import android.widget.RatingBar;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;

import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;

/** Shared, role-agnostic view property application used by Host adapters. */
final class HostViewSupport {
    private static final java.util.WeakHashMap<View, String> BACKGROUND_KEYS =
            new java.util.WeakHashMap<>();
    private static final java.util.WeakHashMap<TextView, Typeface> CUSTOM_FONTS =
            new java.util.WeakHashMap<>();
    private static final java.util.HashMap<String, Typeface> FONT_FILES =
            new java.util.HashMap<>();

    static void applyBackground(View view, SceneNode node) {
        if (view == null) return;
        int bgColor = node.backgroundColor;
        if (bgColor == 0) return;
        android.graphics.drawable.Drawable background = view.getBackground();
        int current = background instanceof android.graphics.drawable.ColorDrawable
                ? ((android.graphics.drawable.ColorDrawable) background).getColor() : 0;
        if (current != bgColor) view.setBackgroundColor(bgColor);
    }

    /** Faithful host-view background: encoded shape spec / guest resource / flat color. */
    static void applyBackground(View view, SceneNode node,
                                SceneAdapterEnvironment environment) {
        if (view == null) return;
        // 不用 node.generation：节点的代数每帧可能变化，但资源/颜色未变时
        // 不应重新装载 Drawable（否则大图背景会反复解码/分配）。
        String key = node.processId + ":" + node.windowId + ":"
                + node.backgroundResourceId + ":"
                + node.guestBackgroundResource + ":" + node.backgroundColor + ":"
                + node.backgroundTint;
        String previous = BACKGROUND_KEYS.get(view);
        if (key.equals(previous)) return;
        android.graphics.drawable.Drawable chosen = null;
        boolean resourceAttempted = false;
        if (node.guestBackgroundResource != 0 && environment != null) {
            resourceAttempted = true;
            android.graphics.drawable.Drawable cached = environment.guestDrawable(
                    view.getContext(), node.guestBackgroundResource);
            if (cached != null) {
                android.graphics.drawable.Drawable.ConstantState state =
                        cached.getConstantState();
                chosen = state != null ? state.newDrawable(view.getResources()).mutate()
                        : cached;
            }
        }
        if (chosen == null && node.backgroundResourceId != 0 && environment != null) {
            resourceAttempted = true;
            com.nestvm.host.scene.model.SceneResource encoded =
                    environment.resource(node.backgroundResourceId);
            if (encoded != null && com.nestvm.host.scene.codec.SceneResourcePayloads.ensure(encoded)) {
                try {
                    chosen = com.nestvm.host.scene.paint.SceneDrawableDecoder.decode(encoded.bytes, encoded.bytesOffset, encoded.bytesLength);
                } finally {
                    com.nestvm.host.scene.codec.SceneResourcePayloads.releaseTransient(encoded);
                }
            }
        }
        if (chosen != null) {
            if (node.backgroundTint != 0) chosen.setTint(node.backgroundTint);
            view.setBackground(chosen);
        } else if (node.backgroundColor != 0) {
            view.setBackgroundColor(node.backgroundColor);
        } else if (resourceAttempted || previous != null || view.getBackground() != null) {
            // Guest 无背景：清掉宿主主题默认背景（Button/EditText 的 Material 底）。
            view.setBackground(null);
        }
        BACKGROUND_KEYS.put(view, key);
    }

    static void applyHint(TextView text, SceneNode node) {
        if (text == null || node == null) return;
        com.nestvm.host.scene.model.SceneTypedProperty hintProp =
                node.typedProperties.get(SceneSemantics.PROPERTY_KEY_HINT_TEXT);
        if (hintProp != null) {
            String hint = hintProp.stringValue();
            CharSequence current = text.getHint();
            if (current == null || !hint.contentEquals(current)) {
                text.setHint(hint);
            }
        }
        com.nestvm.host.scene.model.SceneTypedProperty colorProp =
                node.typedProperties.get(SceneSemantics.PROPERTY_KEY_HINT_COLOR);
        if (colorProp != null) {
            int color = colorProp.uint32Value();
            if (color != 0 && text.getCurrentHintTextColor() != color) {
                text.setHintTextColor(color);
            }
        }
    }

    static void syncText(TextView text, SceneNode node) {
        applyTextStyle(text, node);
        if (node.text == null || node.text.isEmpty()) return;
        CharSequence current = text.getText();
        if (current != null && node.text.contentEquals(current)) return;
        text.setText(node.text);
    }

    static void applyTextStyle(TextView text, SceneNode node) {
        if (text == null) return;
        if (node.textSize > 0f) {
            float currentSize = text.getTextSize();
            if (Math.abs(currentSize - node.textSize) > 0.5f) {
                text.setTextSize(TypedValue.COMPLEX_UNIT_PX, node.textSize);
            }
        }
        if (node.textColor != 0 && text.getCurrentTextColor() != node.textColor) {
            text.setTextColor(node.textColor);
        }
        if (node.textGravity != 0 && text.getGravity() != node.textGravity) {
            text.setGravity(node.textGravity);
        }
        if (node.padding[0] != text.getPaddingLeft()
                || node.padding[1] != text.getPaddingTop()
                || node.padding[2] != text.getPaddingRight()
                || node.padding[3] != text.getPaddingBottom()) {
            text.setPadding(node.padding[0], node.padding[1],
                    node.padding[2], node.padding[3]);
        }
        if (node.text != null && !node.text.isEmpty() && node.textSize > 0f
                && !(text instanceof EditText)) {
            final int nodeWidth = node.bounds[2] - node.bounds[0];
            final int avail = nodeWidth - node.padding[0] - node.padding[2];
            boolean singleLine;
            if (avail > 0) {
                TextPaint probe = new TextPaint();
                probe.setTextSize(node.textSize);
                if (node.textStyle != 0) {
                    probe.setTypeface((node.textStyle & Typeface.BOLD) != 0
                            ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT);
                }
                singleLine = node.text.indexOf('\n') < 0
                        && probe.measureText(node.text) <= avail + 0.5f;
            } else {
                int nodeHeight = node.bounds[3] - node.bounds[1];
                singleLine = nodeHeight > 0
                        && nodeHeight <= (int) Math.ceil(node.textSize * 1.75f) + 4;
            }
            if (singleLine) {
                if (text.getMaxLines() != 1) text.setSingleLine(true);
                if (text.getEllipsize() != null) text.setEllipsize(null);
            } else if (text.getMaxLines() == 1) {
                text.setSingleLine(false);
            }
        }
        if (node.textStyle != 0) {
            Typeface base = (node.textStyle & Typeface.BOLD) != 0
                    ? Typeface.DEFAULT_BOLD : Typeface.DEFAULT;
            Typeface current = text.getTypeface();
            if (current == null || current.getStyle() != node.textStyle) {
                text.setTypeface(base, node.textStyle);
            }
        }
        applyCustomFont(text, node);
    }

    /** Guest custom Typeface (asset/file font) projected via materialized file path. */
    private static void applyCustomFont(TextView text, SceneNode node) {
        com.nestvm.host.scene.model.SceneTypedProperty prop =
                node.typedProperties.get(SceneSemantics.PROPERTY_KEY_CUSTOM_FONT);
        String path = null;
        if (prop != null && prop.payload != null && prop.payload.length > 0) {
            path = new String(prop.payload, java.nio.charset.StandardCharsets.UTF_8);
        }
        if (path == null || path.isEmpty()) {
            if (CUSTOM_FONTS.remove(text) != null) {
                text.setTypeface(Typeface.DEFAULT);
            }
            return;
        }
        Typeface desired = FONT_FILES.get(path);
        if (desired == null) {
            try {
                desired = Typeface.createFromFile(path);
            } catch (Throwable ignored) {
                desired = null;
            }
            if (desired != null) FONT_FILES.put(path, desired);
        }
        if (desired == null) return;
        if (text.getTypeface() != desired) {
            text.setTypeface(desired);
            CUSTOM_FONTS.put(text, desired);
        }
    }

    static void applyWidgetState(View view, SceneNode node) {
        if (view == null || node == null) return;
        if (node.accentColor != 0) applyAccentColor(view, node.accentColor);
        if (view instanceof CheckedTextView) {
            CheckedTextView checked = (CheckedTextView) view;
            if (checked.isChecked() != node.checked) checked.setChecked(node.checked);
            return;
        }
        if (view instanceof CompoundButton) {
            if (((CompoundButton) view).isChecked() != node.checked) {
                ((CompoundButton) view).setChecked(node.checked);
            }
            return;
        }
        if (view instanceof RatingBar) {
            RatingBar bar = (RatingBar) view;
            int stars = node.numStars > 0 ? node.numStars : 5;
            if (bar.getNumStars() != stars) bar.setNumStars(stars);
            if (Math.abs(bar.getRating() - node.rating) > 0.01f) {
                bar.setRating(node.rating);
            }
            return;
        }
        if (view instanceof android.widget.NumberPicker) {
            android.widget.NumberPicker picker = (android.widget.NumberPicker) view;
            if (node.numStars > 0 && picker.getMinValue() != node.numStars) {
                picker.setMinValue(node.numStars);
            }
            if (node.progressMax > 0 && picker.getMaxValue() != node.progressMax) {
                picker.setMaxValue(node.progressMax);
            }
            if (picker.getValue() != node.progress
                    && node.progress >= picker.getMinValue()
                    && node.progress <= picker.getMaxValue()) {
                picker.setValue(node.progress);
            }
            return;
        }
        if (view instanceof android.widget.SearchView) {
            if (node.text != null && !node.text.isEmpty()) {
                android.widget.SearchView search = (android.widget.SearchView) view;
                CharSequence current = search.getQueryHint();
                if (current == null || !node.text.contentEquals(current)) {
                    search.setQueryHint(node.text);
                }
            }
            return;
        }
        if (view instanceof android.widget.CalendarView) {
            android.widget.CalendarView calendar = (android.widget.CalendarView) view;
            long date = (long) node.progress * 86400000L;
            if (date > 0L && calendar.getDate() != date) calendar.setDate(date);
            return;
        }
        if (view instanceof ProgressBar) {
            ProgressBar bar = (ProgressBar) view;
            int max = node.progressMax > 0 ? node.progressMax : 100;
            if (bar.getMax() != max) bar.setMax(max);
            if (bar.getProgress() != node.progress) bar.setProgress(node.progress);
        }
    }

    static void applyAccentColor(View view, int accent) {
        int track = blendOnWhite(accent, 0.45f);
        if (view instanceof Switch) {
            Switch toggle = (Switch) view;
            toggle.setThumbTintList(
                    android.content.res.ColorStateList.valueOf(accent));
            toggle.setTrackTintList(
                    android.content.res.ColorStateList.valueOf(track));
            return;
        }
        if (view instanceof RatingBar) {
            RatingBar bar = (RatingBar) view;
            bar.setProgressTintList(
                    android.content.res.ColorStateList.valueOf(accent));
            return;
        }
        if (view instanceof SeekBar) {
            SeekBar seek = (SeekBar) view;
            seek.setProgressTintList(
                    android.content.res.ColorStateList.valueOf(accent));
            seek.setProgressBackgroundTintList(
                    android.content.res.ColorStateList.valueOf(track));
            seek.setThumbTintList(
                    android.content.res.ColorStateList.valueOf(accent));
            return;
        }
        if (view instanceof ProgressBar) {
            ProgressBar bar = (ProgressBar) view;
            bar.setProgressTintList(
                    android.content.res.ColorStateList.valueOf(accent));
            bar.setIndeterminateTintList(
                    android.content.res.ColorStateList.valueOf(accent));
            bar.setProgressBackgroundTintList(
                    android.content.res.ColorStateList.valueOf(track));
            return;
        }
    }

    static void describeAccessibility(View view, SceneNode node) {
        if (view == null) return;
        view.setContentDescription(node.contentDescription);
        view.setEnabled((node.flags & SceneSemantics.FLAG_ENABLED) != 0);
        view.setSelected((node.flags & SceneSemantics.FLAG_SELECTED) != 0);
    }

    private static int blendOnWhite(int color, float ratio) {
        int alpha = (color >>> 24) & 0xFF;
        int r = (color >>> 16) & 0xFF;
        int g = (color >>> 8) & 0xFF;
        int b = color & 0xFF;
        int outR = Math.round(r * ratio + 255 * (1f - ratio));
        int outG = Math.round(g * ratio + 255 * (1f - ratio));
        int outB = Math.round(b * ratio + 255 * (1f - ratio));
        int outA = alpha == 0 ? 255 : alpha;
        return (outA << 24) | (outR << 16) | (outG << 8) | outB;
    }

    private HostViewSupport() {
    }
}
