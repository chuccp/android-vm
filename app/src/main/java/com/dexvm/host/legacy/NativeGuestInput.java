package com.dexvm.host.legacy;

import com.dexvm.host.NativeBridge;

/** Production adapter from host UI interactions to the native session input queue. */
final class NativeGuestInput implements GuestInputPort {
    static final NativeGuestInput INSTANCE = new NativeGuestInput();

    private NativeGuestInput() {
    }

    @Override
    public String click(int objectId) {
        return NativeBridge.nativeDispatchViewObjectClick(objectId);
    }

    @Override
    public String focus(int objectId, boolean focused) {
        return NativeBridge.nativeDispatchViewFocus(objectId, focused);
    }

    @Override
    public String adapterClick(int objectId, int position, long rowId) {
        return NativeBridge.nativeDispatchViewAdapter(objectId, position, rowId);
    }

    @Override
    public String adapterSelection(int objectId, int position) {
        return NativeBridge.nativeDispatchViewAdapterSelection(objectId, position);
    }

    @Override
    public String longClick(int objectId) {
        return NativeBridge.nativeDispatchViewLongClick(objectId);
    }

    @Override
    public String text(int objectId, String text) {
        return NativeBridge.nativeDispatchViewText(objectId, text);
    }

    @Override
    public String seek(int objectId, int progress, int phase) {
        return NativeBridge.nativeDispatchViewSeek(objectId, progress, phase);
    }

    @Override
    public String rating(int objectId, int milliRating) {
        return NativeBridge.nativeDispatchViewRating(objectId, milliRating);
    }

    @Override
    public String drawer(int objectId, boolean open) {
        return NativeBridge.nativeDispatchViewDrawer(objectId, open);
    }

    @Override
    public String menuClick(int objectId, int itemIndex) {
        return NativeBridge.nativeDispatchViewMenuClick(objectId, itemIndex);
    }

    @Override
    public String fields(int objectId, int a, int b, int c) {
        return NativeBridge.nativeDispatchViewFields(objectId, a, b, c);
    }

    @Override
    public String popupEvent(int token, int kind, int index) {
        return NativeBridge.nativeDispatchPopupEvent(token, kind, index);
    }
}
