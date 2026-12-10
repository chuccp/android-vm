package com.dexvm.host.legacy;

/** Guest-side input dispatch used by the host UI materializer. */
interface GuestInputPort {
    String click(int objectId);
    String focus(int objectId, boolean focused);
    String adapterClick(int objectId, int position, long rowId);
    String adapterSelection(int objectId, int position);
    String longClick(int objectId);
    String text(int objectId, String text);
    String seek(int objectId, int progress, int phase);
    String rating(int objectId, int milliRating);
    String drawer(int objectId, boolean open);
    String menuClick(int objectId, int itemIndex);
    String fields(int objectId, int a, int b, int c);
    String popupEvent(int token, int kind, int index);
}
