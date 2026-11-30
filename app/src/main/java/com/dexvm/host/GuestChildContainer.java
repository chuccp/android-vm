package com.dexvm.host;

import android.view.View;

/** Host widget whose children mirror guest tree nodes rather than normal layout XML. */
interface GuestChildContainer {
    void addGuestChild(View child);

    void removeGuestChild(View child);

    void clearGuestChildren();
}
