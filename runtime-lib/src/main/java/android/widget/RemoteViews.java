package android.widget;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.net.Uri;
import android.os.Bundle;
import android.view.View;

import java.util.ArrayList;
import java.util.List;

public class RemoteViews {
    public static final String EXTRA_CHECKED = "android.widget.RemoteViews.checked";
    public static final String EXTRA_TITLE = "android.widget.RemoteViews.title";
    public static final String EXTRA_TEXT = "android.widget.RemoteViews.text";
    public static final String EXTRA_SUMMARY_TEXT = "android.widget.RemoteViews.summary_text";
    public static final String EXTRA_TEMPLATE = "android.widget.RemoteViews.template";
    public static final String EXTRA_BACKGROUND_IMAGE_URL = "android.widget.RemoteViews.background_image_url";

    public String mPackage;
    public int mLayoutId;
    private final List<Object[]> mActions = new ArrayList<>();
    private boolean mIsWidgetCollectionChild;

    public RemoteViews(String packageName, int layoutId) {
        mPackage = packageName;
        mLayoutId = layoutId;
    }

    public RemoteViews(RemoteViews src) {
        if (src != null) {
            mPackage = src.mPackage;
            mLayoutId = src.mLayoutId;
            mActions.addAll(src.mActions);
            mIsWidgetCollectionChild = src.mIsWidgetCollectionChild;
        }
    }

    public String getPackage() {
        return mPackage;
    }

    public int getLayoutId() {
        return mLayoutId;
    }

    public void setBoolean(int viewId, String methodName, boolean value) {
        addAction(viewId, "setBoolean", methodName, value);
    }

    public void setByte(int viewId, String methodName, byte value) {
        addAction(viewId, "setByte", methodName, value);
    }

    public void setInt(int viewId, String methodName, int value) {
        addAction(viewId, "setInt", methodName, value);
    }

    public void setLong(int viewId, String methodName, long value) {
        addAction(viewId, "setLong", methodName, value);
    }

    public void setShort(int viewId, String methodName, short value) {
        addAction(viewId, "setShort", methodName, value);
    }

    public void setString(int viewId, String methodName, String value) {
        addAction(viewId, "setString", methodName, value);
    }

    public void setCharSequence(int viewId, String methodName, CharSequence value) {
        addAction(viewId, "setCharSequence", methodName, value);
    }

    public void setBitmap(int viewId, String methodName, Bitmap value) {
        addAction(viewId, "setBitmap", methodName, value);
    }

    public void setBundle(int viewId, String methodName, Bundle value) {
        addAction(viewId, "setBundle", methodName, value);
    }

    public void setUri(int viewId, String methodName, Uri value) {
        addAction(viewId, "setUri", methodName, value);
    }

    public void setViewVisibility(int viewId, int visibility) {
        addAction(viewId, "setViewVisibility", visibility);
    }

    public void setTextViewText(int viewId, CharSequence text) {
        addAction(viewId, "setTextViewText", text);
    }

    public void setTextViewTextSize(int viewId, int units, float size) {
        addAction(viewId, "setTextViewTextSize", units, size);
    }

    public void setTextViewCompoundDrawables(int viewId, int left, int top, int right, int bottom) {
        addAction(viewId, "setTextViewCompoundDrawables", left, top, right, bottom);
    }

    public void setTextViewCompoundDrawablesRelative(int viewId, int start, int top, int end,
                                                     int bottom) {
        addAction(viewId, "setTextViewCompoundDrawablesRelative", start, top, end, bottom);
    }

    public void setImageViewResource(int viewId, int srcId) {
        addAction(viewId, "setImageViewResource", srcId);
    }

    public void setImageViewBitmap(int viewId, Bitmap bitmap) {
        addAction(viewId, "setImageViewBitmap", bitmap);
    }

    public void setImageViewUri(int viewId, Uri uri) {
        addAction(viewId, "setImageViewUri", uri);
    }

    public void setProgressBar(int viewId, int max, int progress, boolean indeterminate) {
        addAction(viewId, "setProgressBar", max, progress, indeterminate);
    }

    public void setOnClickPendingIntent(int viewId, PendingIntent pendingIntent) {
        addAction(viewId, "setOnClickPendingIntent", pendingIntent);
    }

    public void setOnClickResponse(int viewId, Object response) {
        addAction(viewId, "setOnClickResponse", response);
    }

    public void setPendingIntentTemplate(int viewId, PendingIntent pendingIntentTemplate) {
        addAction(viewId, "setPendingIntentTemplate", pendingIntentTemplate);
    }

    public void setOnClickFillInIntent(int viewId, Intent fillInIntent) {
        addAction(viewId, "setOnClickFillInIntent", fillInIntent);
    }

    public void setEmptyView(int viewId, int emptyViewId) {
        addAction(viewId, "setEmptyView", emptyViewId);
    }

    public void setContentDescription(int viewId, CharSequence contentDescription) {
        addAction(viewId, "setContentDescription", contentDescription);
    }

    public void setAccessibilityTraversalBefore(int viewId, int nextId) {
        addAction(viewId, "setAccessibilityTraversalBefore", nextId);
    }

    public void setAccessibilityTraversalAfter(int viewId, int nextId) {
        addAction(viewId, "setAccessibilityTraversalAfter", nextId);
    }

    public void setLabelFor(int viewId, int labeledId) {
        addAction(viewId, "setLabelFor", labeledId);
    }

    public void setLightBackgroundLayoutId(int layoutId) {
        mLayoutId = layoutId;
    }

    public void addView(int viewId, RemoteViews nestedView) {
        addAction(viewId, "addView", nestedView);
    }

    public void removeAllViews(int viewId) {
        addAction(viewId, "removeAllViews");
    }

    public void removeViewAt(int viewId, int offset) {
        addAction(viewId, "removeViewAt", offset);
    }

    public void showNext(int viewId) {
        addAction(viewId, "showNext");
    }

    public void showPrevious(int viewId) {
        addAction(viewId, "showPrevious");
    }

    public void setViewLayoutMargin(int viewId, int type, float value, int units) {
        addAction(viewId, "setViewLayoutMargin", type, value, units);
    }

    public View apply(Context context, View parent) {
        return null;
    }

    private void addAction(int viewId, String methodName, Object... args) {
        Object[] row = new Object[args.length + 2];
        row[0] = viewId;
        row[1] = methodName;
        System.arraycopy(args, 0, row, 2, args.length);
        mActions.add(row);
    }
}
