package android.text;

import android.os.Parcelable;

/**
 * AOSP android.text.ParcelableSpan：可随 TextUtils/Spannable 一起 parcel 的 span 标记面。
 */
public interface ParcelableSpan extends Parcelable {
    int getSpanTypeId();
}
