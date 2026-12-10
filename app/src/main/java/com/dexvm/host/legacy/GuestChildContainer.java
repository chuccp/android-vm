package com.dexvm.host.legacy;

import android.view.View;

/** Host widget whose children mirror guest tree nodes rather than normal layout XML. */
interface GuestChildContainer {
    void addGuestChild(View child);

    default void addGuestChild(int objectId, View child) {
        addGuestChild(child);
    }

    void removeGuestChild(View child);

    default void removeGuestChild(int objectId, View child) {
        removeGuestChild(child);
    }

    void clearGuestChildren();
}
