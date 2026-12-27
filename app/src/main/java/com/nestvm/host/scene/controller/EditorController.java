package com.nestvm.host.scene.controller;

import android.content.Context;
import android.graphics.Rect;
import android.view.View;
import android.view.inputmethod.InputMethodManager;
import android.widget.FrameLayout;

import com.nestvm.host.scene.EditorView;
import com.nestvm.host.scene.geometry.SceneGeometry;
import com.nestvm.host.scene.model.SceneNode;
import com.nestvm.host.scene.model.SceneSemantics;
import com.nestvm.host.scene.model.SceneStore;

/** Host IME proxy lifecycle for TEXT_EDITABLE nodes. */
public final class EditorController {
    /** IME 调试日志开关：setprop log.tag.NestVmImeDbg DEBUG 打开，默认关闭。 */
    private static final boolean IME_DBG =
            android.util.Log.isLoggable("NestVmImeDbg", android.util.Log.DEBUG);

    public interface ImeListener {
        void onTextChanged(int objectId, String text, int selectionStart,
                           int selectionEnd, int eventKind);

        void onEditorAction(int objectId, int actionId);
    }

    public interface FocusInvalidator {
        void clearFocus(int objectId);
    }

    private final Context context;
    private final FrameLayout host;
    private final SceneStore store;
    private final SceneGeometry geometry;
    private EditorView editor;
    private ImeListener imeListener;
    private FocusInvalidator focusInvalidator;
    private int lastFocusedObjectId;
    private int hiddenFocusedObjectId;

    public EditorController(Context context, FrameLayout host,
                            SceneStore store, SceneGeometry geometry) {
        this.context = context;
        this.host = host;
        this.store = store;
        this.geometry = geometry;
    }

    public void setImeListener(ImeListener listener) {
        imeListener = listener;
    }

    public void setFocusInvalidator(FocusInvalidator invalidator) {
        focusInvalidator = invalidator;
    }

    public void sync() {
        SceneNode target = null;
        for (SceneNode node : store.index().nodesWithRole(
                SceneSemantics.SCENE_ROLE_TEXT_EDITABLE)) {
            if ((node.flags & SceneSemantics.FLAG_FOCUSED) != 0) {
                target = node;
                break;
            }
        }
        if (target == null) {
            if (IME_DBG && lastFocusedObjectId != 0) {
                android.util.Log.i("NestVmImeDbg", "sync no editable target, clear " + lastFocusedObjectId);
            }
            hideEditor();
            lastFocusedObjectId = 0;
            hiddenFocusedObjectId = 0;
            return;
        }
        if (!geometry.isEffectivelyVisible(target)) {
            int id = target.objectId;
            if (hiddenFocusedObjectId != id) {
                hiddenFocusedObjectId = id;
                if (focusInvalidator != null) focusInvalidator.clearFocus(id);
            }
            hideEditor();
            // Do not auto-show the IME if this section becomes visible again
            // while the stale guest focus flag is still present.
            lastFocusedObjectId = id;
            return;
        }
        hiddenFocusedObjectId = 0;
        boolean newFocus = target.objectId != lastFocusedObjectId;
        if (IME_DBG) {
            android.util.Log.i("NestVmImeDbg", "sync target=" + target.objectId
                    + " cls=" + target.className + " newFocus=" + newFocus
                    + " vis=" + geometry.isEffectivelyVisible(target)
                    + " editorId=" + (editor == null ? -1 : editor.boundObjectId()));
        }
        bindEditor(target, newFocus, newFocus);
        lastFocusedObjectId = target.objectId;
    }

    public void focus(SceneNode node) {
        if (node == null) return;
        if (!geometry.isEffectivelyVisible(node)) {
            hideEditor();
            return;
        }
        boolean focused = (node.flags & SceneSemantics.FLAG_FOCUSED) != 0;
        bindEditor(node, focused, focused);
        if (focused) lastFocusedObjectId = node.objectId;
        hiddenFocusedObjectId = 0;
    }

    private void bindEditor(SceneNode node, boolean requestFocus, boolean showIme) {
        if (editor == null) {
            editor = new EditorView(context, new EditorView.Listener() {
                @Override
                public void onTextChanged(int objectId, String text,
                                          int selectionStart, int selectionEnd,
                                          int eventKind) {
                    if (imeListener != null) {
                        imeListener.onTextChanged(objectId, text,
                                selectionStart, selectionEnd, eventKind);
                    }
                }

                @Override
                public void onEditorAction(int objectId, int actionId) {
                    if (imeListener != null) {
                        imeListener.onEditorAction(objectId, actionId);
                    }
                }
            });
            host.addView(editor, new FrameLayout.LayoutParams(1, 1));
        }
        if (IME_DBG) {
            android.util.Log.i("NestVmImeDbg", "bindEditor id=" + node.objectId
                    + " requestFocus=" + requestFocus + " showIme=" + showIme
                    + " bounds=" + java.util.Arrays.toString(node.bounds));
        }
        editor.bind(node.objectId, node.text, node.inputType, requestFocus);
        editor.setVisibility(View.VISIBLE);
        position(node);
        editor.bringToFront();
        if (showIme) {
            boolean shown = showIme();
            if (IME_DBG) {
                android.util.Log.i("NestVmImeDbg", "showIme result=" + shown
                        + " bound=" + editor.boundObjectId() + " vis=" + editor.getVisibility()
                        + " parent=" + (editor.getParent() != null));
            }
        }
    }

    private void hideEditor() {
        if (editor == null) return;
        if (editor.getVisibility() == View.VISIBLE) {
            hideIme();
            editor.setVisibility(View.GONE);
        }
        editor.clearBinding();
    }

    public boolean isBound(int objectId) {
        return editor != null && editor.boundObjectId() == objectId;
    }

    public boolean isVisibleAt(float x, float y) {
        if (editor == null || editor.getVisibility() != View.VISIBLE) return false;
        float left = editor.getLeft() + editor.getTranslationX();
        float top = editor.getTop() + editor.getTranslationY();
        return x >= left && y >= top
                && x < left + editor.getWidth()
                && y < top + editor.getHeight();
    }

    public boolean isVisible() {
        return editor != null && editor.getVisibility() == View.VISIBLE;
    }

    public void bringToFront() {
        View view = overlayView();
        if (view != null) view.bringToFront();
    }

    /** Visible editor overlay, or null; used to avoid reordering every frame. */
    public View overlayView() {
        return editor != null && editor.getVisibility() == View.VISIBLE
                ? editor : null;
    }

    public boolean showIme() {
        if (editor == null || editor.boundObjectId() == 0) return false;
        InputMethodManager manager =
                context.getSystemService(InputMethodManager.class);
        return manager != null
                && manager.showSoftInput(editor, InputMethodManager.SHOW_IMPLICIT);
    }

    public boolean hideIme() {
        if (editor == null) return false;
        InputMethodManager manager =
                context.getSystemService(InputMethodManager.class);
        return manager != null
                && manager.hideSoftInputFromWindow(editor.getWindowToken(), 0);
    }

    public void position(SceneNode node) {
        if (editor == null || node == null) return;
        int width = Math.max(1, node.bounds[2] - node.bounds[0]);
        int height = Math.max(1, node.bounds[3] - node.bounds[1]);
        android.view.ViewGroup.LayoutParams params = editor.getLayoutParams();
        if (!(params instanceof FrameLayout.LayoutParams)
                || params.width != width || params.height != height) {
            FrameLayout.LayoutParams next =
                    new FrameLayout.LayoutParams(width, height);
            next.leftMargin = 0;
            next.topMargin = 0;
            editor.setLayoutParams(next);
        }
        float[] origin = geometry.absoluteOrigin(node);
        editor.setPivotX(0f);
        editor.setPivotY(0f);
        editor.setX(origin[0]);
        editor.setY(origin[1]);
        editor.setScaleX((float) Math.hypot(node.matrix[0], node.matrix[3]));
        editor.setScaleY((float) Math.hypot(node.matrix[1], node.matrix[4]));
        editor.setRotation((float) Math.toDegrees(
                Math.atan2(node.matrix[3], node.matrix[0])));
        Rect clip = geometry.ancestorClip(node);
        Rect viewport = geometry.scrollViewportClip(node);
        if (viewport != null) {
            if (clip == null) clip = new Rect(viewport);
            else if (!clip.intersect(viewport)) clip.setEmpty();
        }
        if (clip != null) {
            Rect local = new Rect(
                    Math.round(clip.left - origin[0]),
                    Math.round(clip.top - origin[1]),
                    Math.round(clip.right - origin[0]),
                    Math.round(clip.bottom - origin[1]));
            editor.setClipBounds(local);
        } else {
            editor.setClipBounds(null);
        }
    }

    public EditorView view() {
        return editor;
    }

    public void reposition() {
        if (editor == null || editor.getVisibility() != View.VISIBLE) return;
        SceneNode node = store.node(editor.boundObjectId());
        if (node != null) position(node);
    }

    public void release() {
        if (editor != null) {
            host.removeView(editor);
            editor.clearBinding();
            editor = null;
        }
    }
}
