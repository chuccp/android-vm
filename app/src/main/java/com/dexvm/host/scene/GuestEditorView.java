package com.dexvm.host.scene;

import android.content.Context;
import android.graphics.Color;
import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.view.inputmethod.EditorInfo;
import android.view.inputmethod.InputConnection;
import android.view.inputmethod.InputConnectionWrapper;
import android.widget.EditText;

/**
 * The single host IME proxy for Guest editable nodes. It is created only for
 * SceneNodeKind.EDITABLE and never represents ordinary Guest widgets.
 */
public final class GuestEditorView extends EditText {
    public interface Listener {
        void onTextChanged(int objectId, String text, int selectionStart,
                           int selectionEnd, int eventKind);

        void onEditorAction(int objectId, int actionId);
    }

    private final Listener listener;
    private int objectId;
    private boolean syncing;

    public GuestEditorView(Context context, Listener listener) {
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
        this.objectId = objectId;
        syncing = true;
        try {
            String value = text == null ? "" : text;
            if (!value.contentEquals(getText())) {
                setText(value);
                setSelection(value.length());
            } else if (!sameNode) {
                setSelection(value.length());
            }
            setInputType(normalizeInputType(inputType));
        } finally {
            syncing = false;
        }
        setFocusable(true);
        setFocusableInTouchMode(true);
        if (focused) requestFocus();
    }

    public void clearBinding() {
        objectId = 0;
    }

    public int boundObjectId() {
        return objectId;
    }

    private void publish(int kind) {
        if (syncing || objectId == 0) return;
        int start = Math.max(0, getSelectionStart());
        int end = Math.max(0, getSelectionEnd());
        listener.onTextChanged(objectId, getText().toString(), start, end, kind);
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
