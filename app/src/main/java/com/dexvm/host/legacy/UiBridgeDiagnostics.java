package com.dexvm.host.legacy;

import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_BOUNDS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LAYOUT_PARAMS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_MEASURED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ORIENTATION;

import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.util.Log;
import android.view.View;
import android.view.ViewGroup;
import android.widget.TextView;

import com.dexvm.host.legacy.UiBridgeModels.Node;
import com.dexvm.host.legacy.UiBridgeModels.Prop;

import java.util.Map;

final class UiBridgeDiagnostics {
    static void logApplied(String tag, int revision, boolean patch, int nodeCount,
                           int drawCommands, int dirtyCount, View root,
                           Map<Integer, Node> nodes, Map<Integer, View> views) {
        Log.i(tag, "materialized rev=" + revision + (patch ? " patch" : " full")
                + " nodes=" + nodeCount + " drawCmds=" + drawCommands
                + " dirty=" + dirtyCount);
        logLayoutStats(tag, nodes);
        if (!patch) scheduleHostSizeDump(tag, root, nodes, views);
        if (root instanceof TextView) {
            TextView textView = (TextView) root;
            CharSequence text = textView.getText();
            Log.i(tag, "root debug: class=TextView textLen="
                    + (text == null ? -1 : text.length())
                    + " sample=[" + (text == null ? "null"
                    : text.toString().replace('\n', '|'))
                    + "] textSize=" + textView.getTextSize()
                    + " vis=" + textView.getVisibility()
                    + " w=" + textView.getWidth() + " h=" + textView.getHeight());
        } else if (root != null) {
            Log.i(tag, "root debug: class=" + root.getClass().getName());
        }
    }

    private static void scheduleHostSizeDump(String tag, View root,
                                             Map<Integer, Node> nodes,
                                             Map<Integer, View> views) {
        if (root == null) return;
        root.postDelayed(() -> {
            StringBuilder sizes = new StringBuilder();
            int shown = 0;
            for (Node node : nodes.values()) {
                View view = views.get(node.objectId);
                if (view == null || view.getVisibility() == View.GONE) continue;
                if (view.getWidth() <= 0 || view.getHeight() <= 0) continue;
                sizes.append(" [").append(node.className).append(" ")
                        .append(view.getWidth()).append("x").append(view.getHeight()).append("]");
                if (++shown >= 40) break;
            }
            Log.i(tag, "host sizes=" + shown + sizes);
            StringBuilder tree = new StringBuilder();
            dumpHostTree(root, tree, 0, new int[] {70});
            Log.i(tag, "host tree" + tree);
            StringBuilder cover = new StringBuilder();
            for (View view : views.values()) {
                if (view.getVisibility() != View.VISIBLE) continue;
                if (view.getWidth() < 500 || view.getHeight() < 500) continue;
                Drawable drawable = view.getBackground();
                int color = drawable instanceof ColorDrawable
                        ? ((ColorDrawable) drawable).getColor() : 0;
                if (color == 0) continue;
                String nodeClass = "?";
                for (Node node : nodes.values()) {
                    if (views.get(node.objectId) == view) {
                        nodeClass = node.className;
                        break;
                    }
                }
                cover.append(" [").append(view.getClass().getSimpleName()).append("<")
                        .append(nodeClass).append("> ").append(view.getWidth()).append("x")
                        .append(view.getHeight()).append(" bg=#")
                        .append(Integer.toHexString(color)).append(" a=").append(view.getAlpha())
                        .append(" kids=")
                        .append(view instanceof ViewGroup ? ((ViewGroup) view).getChildCount() : -1)
                        .append("]");
            }
            Log.i(tag, "full-bg views" + cover);
        }, 800);
    }

    private static void dumpHostTree(View view, StringBuilder output, int depth, int[] budget) {
        if (view == null || budget[0] <= 0) return;
        budget[0]--;
        int background = 0;
        Drawable drawable = view.getBackground();
        if (drawable instanceof ColorDrawable) background = ((ColorDrawable) drawable).getColor();
        output.append("  ".repeat(depth))
                .append(view.getClass().getSimpleName()).append(" ")
                .append(view.getWidth()).append("x").append(view.getHeight())
                .append(" vis=").append(view.getVisibility()).append(" a=")
                .append(view.getAlpha()).append(" bg=#")
                .append(Integer.toHexString(background)).append('\n');
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                dumpHostTree(group.getChildAt(i), output, depth + 1, budget);
            }
        }
    }

    private static void logLayoutStats(String tag, Map<Integer, Node> nodes) {
        int positive = 0;
        int zero = 0;
        StringBuilder sample = new StringBuilder();
        for (Node node : nodes.values()) {
            Prop bounds = node.prop(PROP_BOUNDS);
            boolean valid = bounds != null
                    && bounds.rect[2] - bounds.rect[0] > 0
                    && bounds.rect[3] - bounds.rect[1] > 0;
            if (valid) {
                positive++;
                continue;
            }
            zero++;
            if (zero <= 6) {
                Prop lp = node.prop(PROP_LAYOUT_PARAMS);
                Prop measured = node.prop(PROP_MEASURED);
                sample.append(" [").append(node.className)
                        .append(" lp=").append(lp != null
                                ? lp.rect[0] + "x" + lp.rect[1] : "?")
                        .append(" m=").append(measured != null
                                ? measured.rect[0] + "x" + measured.rect[1] : "?")
                        .append("]");
            }
        }
        StringBuilder key = new StringBuilder();
        int keyCount = 0;
        for (Node node : nodes.values()) {
            String cls = node.className != null ? node.className : "";
            if (keyCount >= 10) break;
            if (!(cls.contains("BottomNav") || cls.contains("TabLayout")
                    || cls.contains("Toolbar") || cls.contains("Search"))) {
                continue;
            }
            Prop bounds = node.prop(PROP_BOUNDS);
            Prop lp = node.prop(PROP_LAYOUT_PARAMS);
            Prop measured = node.prop(PROP_MEASURED);
            Prop orientation = node.prop(PROP_ORIENTATION);
            key.append(" [").append(cls)
                    .append(" b=").append(bounds != null
                            ? (bounds.rect[2] - bounds.rect[0]) + "x"
                            + (bounds.rect[3] - bounds.rect[1]) : "?")
                    .append(" lp=").append(lp != null
                            ? lp.rect[0] + "x" + lp.rect[1] : "?")
                    .append(" m=").append(measured != null
                            ? measured.rect[0] + "x" + measured.rect[1] : "?")
                    .append(" o=").append(orientation != null
                            ? orientation.asInt() : "?")
                    .append("]");
            keyCount++;
        }
        Log.i(tag, "layout bounds+=" + positive + " bounds0=" + zero + sample + key);
    }

    private UiBridgeDiagnostics() {
    }
}
