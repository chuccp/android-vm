package com.nestvm.host.scene;

import android.content.Context;
import android.graphics.Color;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;
import android.widget.EditText;
import java.util.ArrayList;

/**
 * The single host IME proxy for Guest editable nodes. It is created only for
 * SceneNodeKind.EDITABLE and never represents ordinary Guest widgets.
 */
public final class EditorView extends EditText {
    public interface Listener {
        void onTextChanged(int objectId, String text, int selectionStart,
                           int selectionEnd, int eventKind);

        void onEditorAction(int objectId, int actionId);
    }

    private final Listener listener;
    private int objectId;
    private boolean syncing;
    private int lastInputType = -1;
    /** 最近通过 IME 发布给 guest 的文本（含历史前缀），用于识别场景快照回显的陈旧文本，
     *  避免 user 连续输入时被上一帧 GPU/guest 快照回写截断（输入丢字）。 */
    private final ArrayList<String> recentPublished = new ArrayList<>();

    public EditorView(Context context, Listener listener) {
        super(context);
        this.listener = listener;
        setSingleLine(false);
        setBackgroundColor(Color.TRANSPARENT);
        setPadding(0, 0, 0, 0);
        setIncludeFontPadding(false);
        addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable editable) {
                publish(0);
            }
        });
    }

    public void bind(int objectId, String text, int inputType, boolean focused) {
        boolean sameNode = this.objectId == objectId;
        if (!sameNode) recentPublished.clear();
        this.objectId = objectId;
        String value = text == null ? "" : text;
        syncing = true;
        try {
            if (!value.contentEquals(getText())) {
                // 同一可编辑节点仍有焦点时，场景快照可能落后于宿主 IME 刚输入的文本。
                // 若快照文本正是我们此前发布过的旧值（前缀），保留宿主文本和光标；
                // 其他差异才视为 guest 侧程序化改值（如清空/格式化）。
                boolean staleOwnEcho = sameNode && isFocused()
                        && recentPublished.contains(value);
                if (!staleOwnEcho) {
                    setText(value);
                    setSelection(value.length());
                    recentPublished.clear();
                }
            } else if (!sameNode) {
                setSelection(value.length());
            }
            int normalizedType = normalizeInputType(inputType);
            if (normalizedType != lastInputType) {
                setInputType(normalizedType);
                lastInputType = normalizedType;
            }
        } finally {
            syncing = false;
        }
        setFocusable(true);
        setFocusableInTouchMode(true);
        if (focused) requestFocus();
    }

    public void clearBinding() {
        objectId = 0;
        lastInputType = -1;
        recentPublished.clear();
    }

    public int boundObjectId() {
        return objectId;
    }

    private void publish(int kind) {
        if (syncing || objectId == 0) return;
        int start = Math.max(0, getSelectionStart());
        int end = Math.max(0, getSelectionEnd());
        String text = getText().toString();
        if (text != null && !text.isEmpty()
                && (recentPublished.isEmpty()
                    || !recentPublished.get(recentPublished.size() - 1).equals(text))) {
            recentPublished.add(text);
            if (recentPublished.size() > 32) recentPublished.remove(0);
        }
        listener.onTextChanged(objectId, text, start, end, kind);
    }

    @Override
    public InputConnection onCreateInputConnection(EditorInfo outAttrs) {
        InputConnection delegate = super.onCreateInputConnection(outAttrs);
        if (delegate == null) return null;
        outAttrs.imeOptions |= EditorInfo.IME_FLAG_NO_EXTRACT_UI;
        return new InputConnectionWrapper(delegate, true) {
            @Override
            public boolean commitText(CharSequence text, int newCursorPosition) {
                boolean result = super.commitText(text, newCursorPosition);
                post(() -> publish(1));
                return result;
            }

            @Override
            public boolean setComposingText(CharSequence text, int newCursorPosition) {
                boolean result = super.setComposingText(text, newCursorPosition);
                post(() -> publish(2));
                return result;
            }

            @Override
            public boolean finishComposingText() {
                boolean result = super.finishComposingText();
                post(() -> publish(3));
                return result;
            }

            @Override
            public boolean deleteSurroundingText(int beforeLength, int afterLength) {
                boolean result = super.deleteSurroundingText(beforeLength, afterLength);
                post(() -> publish(1));
                return result;
            }

            @Override
            public boolean performEditorAction(int actionCode) {
                if (objectId != 0) listener.onEditorAction(objectId, actionCode);
                return super.performEditorAction(actionCode);
            }
        };
    }

    private static int normalizeInputType(int type) {
        int klass = type & InputType.TYPE_MASK_CLASS;
        return klass == 0 ? InputType.TYPE_CLASS_TEXT : type;
    }
}
