package android.widget;

import android.app.PendingIntent;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BlendMode;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.Icon;
import android.net.Uri;
import android.os.Parcel;
import android.os.Parcelable;
import android.view.LayoutInflater;
import android.view.View;
import android.view.ViewGroup;

import java.util.ArrayList;
import java.util.List;
import java.util.Map;

/** Replayable RemoteViews action program that inflates and applies to real views. */
public class RemoteViews implements LayoutInflater.Filter, Parcelable, Cloneable {
    private static final int TAG_CHRONOMETER_COUNT_DOWN = 0x6f010001;
    private static final int TAG_STYLUS_PENDING_INTENT = 0x6f010002;
    private static final int TAG_PENDING_INTENT_TEMPLATE = 0x6f010003;
    private static final int TAG_FILL_IN_INTENT = 0x6f010004;
    private static final int TAG_REMOTE_ADAPTER_INTENT = 0x6f010005;
    private static final int RESOURCE_TEXT = 1;
    private static final int RESOURCE_COLOR = 2;
    private static final int RESOURCE_COLOR_STATE_LIST = 3;
    private static final int RESOURCE_DIMEN = 4;
    private static final int RESOURCE_FLOAT_DIMEN = 5;
    public static final String EXTRA_CHECKED = "android.widget.extra.CHECKED";
    public static final String EXTRA_SHARED_ELEMENT_BOUNDS =
            "android.widget.extra.SHARED_ELEMENT_BOUNDS";
    public static final int MARGIN_LEFT = 0;
    public static final int MARGIN_TOP = 1;
    public static final int MARGIN_RIGHT = 2;
    public static final int MARGIN_BOTTOM = 3;
    public static final int MARGIN_START = 4;
    public static final int MARGIN_END = 5;
    public interface OnClickHandler {
        boolean onClickHandler(View view, PendingIntent pendingIntent,
                               android.content.Intent fillInIntent);
    }

    private interface Action {
        void apply(View root, OnClickHandler handler);
    }

    private final String packageName;
    private final int layoutId;
    private final ArrayList<Action> actions = new ArrayList<>();
    private int viewId = View.NO_ID;
    private int lightBackgroundLayoutId;

    public RemoteViews(String packageName, int layoutId) {
        this.packageName = packageName;
        this.layoutId = layoutId;
    }

    public RemoteViews(String packageName, int layoutId, int lightBackgroundLayoutId) {
        this(packageName, layoutId != 0 ? layoutId : lightBackgroundLayoutId);
    }

    public RemoteViews(android.widget.RemoteViews$DrawInstructions instructions) {
        this(null, 0);
    }

    public RemoteViews(Map<android.util.SizeF, RemoteViews> remoteViews) {
        this(firstRemoteView(remoteViews));
    }

    public RemoteViews(Parcel in) {
        this(in.readString(), in.readInt());
        viewId = in.readInt();
        lightBackgroundLayoutId = in.readInt();
    }

    private static RemoteViews firstRemoteView(Map<android.util.SizeF, RemoteViews> views) {
        if (views == null || views.isEmpty()) return null;
        return views.values().iterator().next();
    }

    public RemoteViews(RemoteViews landscape, RemoteViews portrait) {
        this(landscape != null ? landscape.packageName : portrait == null ? null : portrait.packageName,
                landscape != null ? landscape.layoutId : portrait == null ? 0 : portrait.layoutId);
        if (landscape != null) actions.addAll(landscape.actions);
        if (portrait != null) actions.addAll(portrait.actions);
    }

    public RemoteViews(RemoteViews src) {
        this(src == null ? null : src.packageName, src == null ? 0 : src.layoutId);
        if (src != null) actions.addAll(src.actions);
    }

    public int getLayoutId() { return layoutId; }
    public String getPackage() { return packageName; }
    public int getViewId() { return viewId; }
    public void setLightBackgroundLayoutId(int value) { lightBackgroundLayoutId = value; }

    @Override public boolean onLoadClass(Class<?> clazz) { return true; }
    @Override public RemoteViews clone() {
        return new RemoteViews(this);
    }

    private void add(final int viewId, Action action) { actions.add(action); }

    public void setTextViewText(final int viewId, final CharSequence text) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof TextView) ((TextView) view).setText(text);
            }
        });
    }

    public void setTextViewTextSize(final int viewId, final int units, final float size) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof TextView) ((TextView) view).setTextSize(units, size);
            }
        });
    }

    public void setViewVisibility(final int viewId, final int visibility) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view != null) view.setVisibility(visibility);
            }
        });
    }

    public void setImageViewResource(final int viewId, final int srcId) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof ImageView) ((ImageView) view).setImageResource(srcId);
            }
        });
    }

    public void setImageViewBitmap(final int viewId, final Bitmap bitmap) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof ImageView) ((ImageView) view).setImageBitmap(bitmap);
            }
        });
    }

    public void setImageViewIcon(final int viewId, final android.graphics.drawable.Icon icon) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof ImageView && icon != null) {
                    Drawable drawable = icon.loadDrawable(root.getContext());
                    ((ImageView) view).setImageDrawable(drawable);
                }
            }
        });
    }

    public void setInt(final int viewId, final String methodName, final int value) { setValue(viewId, methodName, value); }
    public void setBoolean(final int viewId, final String methodName, final boolean value) { setValue(viewId, methodName, value); }
    public void setLong(final int viewId, final String methodName, final long value) { setValue(viewId, methodName, value); }
    public void setCharSequence(final int viewId, final String methodName, final CharSequence value) { setValue(viewId, methodName, value); }
    public void setByte(int viewId, String methodName, byte value) {
        setValue(viewId, methodName, value);
    }
    public void setChar(int viewId, String methodName, char value) {
        setValue(viewId, methodName, value);
    }
    public void setShort(int viewId, String methodName, short value) {
        setValue(viewId, methodName, value);
    }
    public void setFloat(int viewId, String methodName, float value) {
        setValue(viewId, methodName, value);
    }
    public void setDouble(int viewId, String methodName, double value) {
        setValue(viewId, methodName, value);
    }
    public void setString(int viewId, String methodName, String value) {
        setValue(viewId, methodName, value);
    }
    public void setUri(int viewId, String methodName, Uri value) {
        setValue(viewId, methodName, value);
    }
    public void setBitmap(int viewId, String methodName, Bitmap value) {
        setValue(viewId, methodName, value);
    }
    public void setBundle(int viewId, String methodName, android.os.Bundle value) {
        setValue(viewId, methodName, value);
    }
    public void setIcon(int viewId, String methodName, Icon value) {
        setValue(viewId, methodName, value);
    }
    public void setIcon(int viewId, String methodName, Icon value, Icon fallback) {
        setValue(viewId, methodName, value != null ? value : fallback);
    }
    public void setBlendMode(int viewId, String methodName, BlendMode value) {
        setValue(viewId, methodName, value);
    }
    public void setIntent(int viewId, String methodName, android.content.Intent value) {
        setValue(viewId, methodName, value);
    }
    public void setColor(int viewId, String methodName, int value) {
        setValue(viewId, methodName, value);
    }
    public void setColorInt(int viewId, String methodName, int color, int alpha) {
        setValue(viewId, methodName,
                (color & 0x00ffffff) | ((alpha & 0xff) << 24));
    }
    public void setColorStateList(int viewId, String methodName,
                                  android.content.res.ColorStateList value) {
        setValue(viewId, methodName, value);
    }
    public void setColorStateList(int viewId, String methodName,
            android.content.res.ColorStateList value,
            android.content.res.ColorStateList fallback) {
        setValue(viewId, methodName, value != null ? value : fallback);
    }
    public void setColorStateList(int viewId, String methodName, int resourceId) {
        setResourceValue(viewId, methodName, resourceId, false, RESOURCE_COLOR_STATE_LIST);
    }
    public void setCharSequence(int viewId, String methodName, int resourceId) {
        setResourceValue(viewId, methodName, resourceId, false, RESOURCE_TEXT);
    }
    public void setCharSequenceAttr(int viewId, String methodName, int attrId) {
        setResourceValue(viewId, methodName, attrId, true, RESOURCE_TEXT);
    }
    public void setColorAttr(int viewId, String methodName, int attrId) {
        setResourceValue(viewId, methodName, attrId, true, RESOURCE_COLOR);
    }
    public void setColorStateListAttr(int viewId, String methodName, int attrId) {
        setResourceValue(viewId, methodName, attrId, true, RESOURCE_COLOR_STATE_LIST);
    }
    public void setIntDimen(int viewId, String methodName, int value) {
        setValue(viewId, methodName, value);
    }
    public void setIntDimen(int viewId, String methodName, float value, int unit) {
        setValue(viewId, methodName, Math.round(value));
    }
    public void setIntDimenAttr(int viewId, String methodName, int attrId) {
        setResourceValue(viewId, methodName, attrId, true, RESOURCE_DIMEN);
    }
    public void setFloatDimen(int viewId, String methodName, int value) {
        setValue(viewId, methodName, (float) value);
    }
    public void setFloatDimen(int viewId, String methodName, float value, int unit) {
        setValue(viewId, methodName, value);
    }
    public void setFloatDimenAttr(int viewId, String methodName, int attrId) {
        setResourceValue(viewId, methodName, attrId, true, RESOURCE_FLOAT_DIMEN);
    }
    public void setTextColor(int viewId, int color) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target instanceof TextView) ((TextView) target).setTextColor(color);
        });
    }
    public void setCompoundButtonChecked(int viewId, boolean checked) {
        setValue(viewId, "setChecked", checked);
    }
    public void setRadioGroupChecked(int viewId, int checkedId) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target instanceof RadioGroup) ((RadioGroup) target).check(checkedId);
        });
    }
    public void setChronometerCountDown(int viewId, boolean countDown) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target != null) target.setTag(TAG_CHRONOMETER_COUNT_DOWN,
                    Boolean.valueOf(countDown));
        });
    }
    public void setTextViewCompoundDrawables(int viewId, int left, int top,
                                             int right, int bottom) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target instanceof TextView) {
                ((TextView) target).setCompoundDrawablesWithIntrinsicBounds(
                        left, top, right, bottom);
            }
        });
    }
    public void setTextViewCompoundDrawablesRelative(int viewId, int start, int top,
                                                     int end, int bottom) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target instanceof TextView) {
                if (target.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL) {
                    ((TextView) target).setCompoundDrawablesWithIntrinsicBounds(
                            end, top, start, bottom);
                } else {
                    ((TextView) target).setCompoundDrawablesWithIntrinsicBounds(
                            start, top, end, bottom);
                }
            }
        });
    }
    public void setImageViewUri(int viewId, Uri uri) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target instanceof ImageView) ((ImageView) target).setImageURI(uri);
        });
    }
    public void setAccessibilityTraversalAfter(int viewId, int afterId) {
        setValue(viewId, "setAccessibilityTraversalAfter", afterId);
    }
    public void setAccessibilityTraversalBefore(int viewId, int beforeId) {
        setValue(viewId, "setAccessibilityTraversalBefore", beforeId);
    }
    public void setLabelFor(int viewId, int labeledId) {
        setValue(viewId, "setLabelFor", labeledId);
    }
    public void setAppWidgetEventTag(int viewId, int tagId) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target != null) target.setTag(tagId, Boolean.TRUE);
        });
    }
    public void setOnStylusHandwritingPendingIntent(int viewId,
                                                    PendingIntent pendingIntent) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target != null) target.setTag(TAG_STYLUS_PENDING_INTENT,
                    pendingIntent);
        });
    }
    public void setPendingIntentTemplate(int viewId, PendingIntent pendingIntent) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target != null) target.setTag(TAG_PENDING_INTENT_TEMPLATE,
                    pendingIntent);
        });
    }
    public void setOnClickFillInIntent(int viewId, final android.content.Intent fillInIntent) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target != null) target.setTag(TAG_FILL_IN_INTENT, fillInIntent);
        });
    }
    public void setOnClickResponse(
            int viewId, final android.widget.RemoteViews$RemoteResponse response) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target == null || response == null) return;
            target.setOnClickListener(view -> {
                if (handler != null && response.pendingIntent != null
                        && handler.onClickHandler(view, response.pendingIntent,
                                response.fillInIntent)) return;
                if (response.pendingIntent != null) response.pendingIntent.send();
            });
        });
    }
    public void setOnCheckedChangeResponse(
            int viewId, final android.widget.RemoteViews$RemoteResponse response) {
        add(viewId, (root, handler) -> {
            View target = root.findViewById(viewId);
            if (target instanceof CompoundButton && response != null) {
                ((CompoundButton) target).setOnCheckedChangeListener((button, checked) -> {
                    if (handler == null || response.pendingIntent == null
                            || !handler.onClickHandler(button, response.pendingIntent,
                                    response.fillInIntent)) {
                        if (response.pendingIntent != null) response.pendingIntent.send();
                    }
                });
            }
        });
    }

    private void setValue(final int viewId, final String methodName, final Object value) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view == null) return;
                try {
                    java.lang.reflect.Method method = findMethod(view.getClass(), methodName, value);
                    if (method != null) {
                        method.setAccessible(true);
                        method.invoke(view, value);
                    }
                } catch (Throwable ignored) { }
            }
        });
    }

    private void setResourceValue(final int viewId, final String methodName,
                                  final int resourceId, final boolean fromAttribute,
                                  final int resourceKind) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view == null || resourceId == 0) return;
            Object value = null;
            Context context = root.getContext();
            if (fromAttribute) {
                android.content.res.TypedArray array =
                        context.obtainStyledAttributes(new int[] {resourceId});
                if (resourceKind == RESOURCE_TEXT) value = array.getText(0);
                else if (resourceKind == RESOURCE_COLOR) value = array.getColor(0, 0);
                else if (resourceKind == RESOURCE_COLOR_STATE_LIST) {
                    value = array.getColorStateList(0);
                } else if (resourceKind == RESOURCE_DIMEN) {
                    value = array.getDimensionPixelSize(0, 0);
                } else if (resourceKind == RESOURCE_FLOAT_DIMEN) {
                    value = array.getDimension(0, 0f);
                }
                array.recycle();
            } else if (resourceKind == RESOURCE_TEXT) {
                value = context.getResources().getText(resourceId);
            } else if (resourceKind == RESOURCE_COLOR) {
                value = context.getResources().getColor(resourceId, null);
            } else if (resourceKind == RESOURCE_COLOR_STATE_LIST) {
                value = context.getResources().getColorStateList(resourceId, null);
            }
            if (value == null) return;
            java.lang.reflect.Method method = findMethod(view.getClass(), methodName, value);
            if (method == null) return;
            try {
                method.setAccessible(true);
                method.invoke(view, value);
            } catch (Throwable ignored) {
            }
        });
    }

    public void setOnClickPendingIntent(final int viewId, final PendingIntent pendingIntent) {
        add(viewId, new Action() {
            @Override public void apply(final View root, final OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view == null) return;
                view.setOnClickListener(new View.OnClickListener() {
                    @Override public void onClick(View v) {
                        if (handler == null || !handler.onClickHandler(v, pendingIntent, null)) {
                            pendingIntent.send();
                        }
                    }
                });
            }
        });
    }

    public void setEmptyView(final int viewId, final int emptyViewId) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                View empty = root.findViewById(emptyViewId);
                if (view instanceof AbsListView) ((AbsListView) view).setEmptyView(empty);
            }
        });
    }

    public void addStableView(int viewId, RemoteViews nestedView, int stableId) {
        addView(viewId, nestedView);
    }

    public void setRemoteAdapter(int viewId, final android.content.Intent intent) {
        setRemoteAdapter(viewId, 0, intent);
    }
    public void setRemoteAdapter(final int viewId, final int itemViewId,
                                 final android.content.Intent intent) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view != null) view.setTag(TAG_REMOTE_ADAPTER_INTENT, intent);
        });
    }
    public void setRemoteAdapter(final int viewId,
                                 final android.widget.RemoteViews$RemoteCollectionItems items) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view instanceof AbsListView && items != null) {
                ((AbsListView) view).setAdapter(
                        new RemoteCollectionAdapter(root.getContext(), items));
            }
        });
    }
    public void setScrollPosition(final int viewId, final int position) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view instanceof ListView) {
                ((ListView) view).setSelection(Math.max(0, position));
            } else if (view instanceof AbsSpinner) {
                ((AbsSpinner) view).setSelection(Math.max(0, position));
            }
        });
    }
    public void setRelativeScrollPosition(final int viewId, final int percent) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            int count = 0;
            if (view instanceof AdapterView) count = ((AdapterView<?>) view).getCount();
            else if (view instanceof AbsSpinner) count = ((AbsSpinner) view).getCount();
            int position = count == 0 ? 0
                    : Math.max(0, Math.min(count - 1, count * percent / 100));
            if (view instanceof ListView) ((ListView) view).setSelection(position);
            else if (view instanceof AbsSpinner) {
                ((AbsSpinner) view).setSelection(position);
            }
        });
    }
    public void setDisplayedChild(final int viewId, final int childIndex) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view instanceof ViewAnimator) {
                ((ViewAnimator) view).setDisplayedChild(childIndex);
            }
        });
    }
    public void showNext(final int viewId) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view instanceof ViewAnimator) ((ViewAnimator) view).showNext();
        });
    }
    public void showPrevious(final int viewId) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view instanceof ViewAnimator) ((ViewAnimator) view).showPrevious();
        });
    }

    public void addView(final int viewId, final RemoteViews nestedView) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof ViewGroup && nestedView != null) {
                    ((ViewGroup) view).addView(nestedView.apply(root.getContext(), null, handler));
                }
            }
        });
    }

    public void removeAllViews(final int viewId) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof ViewGroup) ((ViewGroup) view).removeAllViews();
            }
        });
    }

    public void setViewLayoutMargin(final int viewId, final int type, final float margin) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (!(view.getLayoutParams() instanceof ViewGroup.MarginLayoutParams)) return;
                ViewGroup.MarginLayoutParams lp = (ViewGroup.MarginLayoutParams) view.getLayoutParams();
                int value = Math.round(margin);
                if (type == MARGIN_LEFT) lp.leftMargin = value;
                else if (type == MARGIN_TOP) lp.topMargin = value;
                else if (type == MARGIN_RIGHT) lp.rightMargin = value;
                else if (type == MARGIN_BOTTOM) lp.bottomMargin = value;
                else if (type == MARGIN_START) {
                    if (root.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL) {
                        lp.rightMargin = value;
                    } else {
                        lp.leftMargin = value;
                    }
                } else if (type == MARGIN_END) {
                    if (root.getLayoutDirection() == View.LAYOUT_DIRECTION_RTL) {
                        lp.leftMargin = value;
                    } else {
                        lp.rightMargin = value;
                    }
                }
                view.setLayoutParams(lp);
            }
        });
    }

    public void setViewLayoutMargin(int viewId, int type, float margin, int units) {
        setViewLayoutMargin(viewId, type, margin);
    }
    public void setViewLayoutMarginDimen(int viewId, int type, int dimen) {
        setViewLayoutMargin(viewId, type, dimen);
    }
    public void setViewLayoutMarginAttr(int viewId, int type, int attr) {
        setViewLayoutMargin(viewId, type, attr);
    }

    public void setViewLayoutWidth(final int viewId, final float width, final int units) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view == null || view.getLayoutParams() == null) return;
            ViewGroup.LayoutParams params = view.getLayoutParams();
            params.width = Math.round(width);
            view.setLayoutParams(params);
        });
    }
    public void setViewLayoutWidthDimen(int viewId, int width) {
        setViewLayoutWidth(viewId, width, 0);
    }
    public void setViewLayoutWidthAttr(int viewId, int attr) {
        setViewLayoutWidth(viewId, attr, 0);
    }
    public void setViewLayoutHeight(final int viewId, final float height, final int units) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view == null || view.getLayoutParams() == null) return;
            ViewGroup.LayoutParams params = view.getLayoutParams();
            params.height = Math.round(height);
            view.setLayoutParams(params);
        });
    }
    public void setViewLayoutHeightDimen(int viewId, int height) {
        setViewLayoutHeight(viewId, height, 0);
    }
    public void setViewLayoutHeightAttr(int viewId, int attr) {
        setViewLayoutHeight(viewId, attr, 0);
    }
    public void setViewOutlinePreferredRadius(int viewId, float radius, int units) {
        add(viewId, (root, handler) -> {
            View view = root.findViewById(viewId);
            if (view != null) {
                view.setOutlineProvider(
                        new android.widget.RemoteViews$RemoteViewOutlineProvider(radius));
                view.setClipToOutline(true);
            }
        });
    }
    public void setViewOutlinePreferredRadiusDimen(int viewId, int radius) {
        setViewOutlinePreferredRadius(viewId, radius, 0);
    }
    public void setViewOutlinePreferredRadiusAttr(int viewId, int attr) {
        setViewOutlinePreferredRadius(viewId, attr, 0);
    }

    public void setChronometer(final int viewId, final long base, final String format,
                               final boolean started) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof Chronometer) {
                    Chronometer c = (Chronometer) view;
                    c.setBase(base);
                    c.setFormat(format);
                    if (started) c.start(); else c.stop();
                }
            }
        });
    }

    public void setContentDescription(final int viewId, final CharSequence contentDescription) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view != null) view.setContentDescription(contentDescription);
            }
        });
    }

    public void setProgressBar(final int viewId, final int max, final int progress,
                               final boolean indeterminate) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view instanceof ProgressBar) {
                    ProgressBar bar = (ProgressBar) view;
                    bar.setMax(max);
                    bar.setProgress(progress);
                    bar.setIndeterminate(indeterminate);
                }
            }
        });
    }

    public void setViewPadding(final int viewId, final int left, final int top,
                               final int right, final int bottom) {
        add(viewId, new Action() {
            @Override public void apply(View root, OnClickHandler handler) {
                View view = root.findViewById(viewId);
                if (view != null) view.setPadding(left, top, right, bottom);
            }
        });
    }

    public void setViewPadding(final int viewId, final float left, final float top,
                               final float right, final float bottom, final int units) {
        setViewPadding(viewId, Math.round(left), Math.round(top),
                Math.round(right), Math.round(bottom));
    }

    public View apply(Context context, ViewGroup parent) {
        return apply(context, parent, null);
    }

    public View apply(Context context, ViewGroup parent, OnClickHandler handler) {
        View root = LayoutInflater.from(context).inflate(layoutId, parent, false);
        reapply(context, root, handler);
        return root;
    }

    public View inflate(Context context, ViewGroup parent) {
        return LayoutInflater.from(context).inflate(layoutId, parent, false);
    }

    public void reapply(Context context, View view) {
        reapply(context, view, null);
    }

    private void reapply(Context context, View view, OnClickHandler handler) {
        for (Action action : actions) action.apply(view, handler);
    }

    private static final class RemoteCollectionAdapter extends BaseAdapter {
        private final Context context;
        private final android.widget.RemoteViews$RemoteCollectionItems items;

        RemoteCollectionAdapter(
                Context context, android.widget.RemoteViews$RemoteCollectionItems items) {
            this.context = context;
            this.items = items;
        }
        @Override public int getCount() { return items.getItemCount(); }
        @Override public Object getItem(int position) { return items.getItemView(position); }
        @Override public long getItemId(int position) { return items.getItemId(position); }
        @Override public boolean hasStableIds() { return items.hasStableIds(); }
        @Override public int getViewTypeCount() { return items.getViewTypeCount(); }
        @Override public int getItemViewType(int position) { return 0; }
        @Override public View getView(int position, View convertView, ViewGroup parent) {
            RemoteViews remoteViews = items.getItemView(position);
            return remoteViews == null ? null : remoteViews.apply(context, parent);
        }
    }

    private static java.lang.reflect.Method findMethod(Class<?> type, String name, Object value) {
        for (java.lang.reflect.Method method : type.getMethods()) {
            if (!method.getName().equals(name) || method.getParameterTypes().length != 1) continue;
            if (value == null || method.getParameterTypes()[0].isInstance(value)) return method;
            Class<?> p = method.getParameterTypes()[0];
            if (value instanceof Number && (p == byte.class || p == short.class
                    || p == int.class || p == long.class || p == float.class
                    || p == double.class)) return method;
            if (value instanceof Character && p == char.class) return method;
            if (value instanceof Boolean && p == boolean.class) return method;
        }
        return null;
    }

    @Override public int describeContents() { return 0; }

    @Override
    public void writeToParcel(Parcel dest, int flags) {
        dest.writeString(packageName);
        dest.writeInt(layoutId);
        dest.writeInt(viewId);
        dest.writeInt(lightBackgroundLayoutId);
    }

    public static final Parcelable.Creator<RemoteViews> CREATOR =
            new Parcelable.Creator<RemoteViews>() {
                @Override public RemoteViews createFromParcel(Parcel source) {
                    return new RemoteViews(source);
                }
                @Override public RemoteViews[] newArray(int size) {
                    return new RemoteViews[size];
                }
            };
}
