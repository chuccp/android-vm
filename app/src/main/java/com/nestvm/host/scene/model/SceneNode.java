package com.nestvm.host.scene.model;

import java.util.LinkedHashMap;
import java.util.Map;

/** One immutable semantic Scene node (SCN1 v12). */
public final class SceneNode {
    public int processId;
    public int windowId;
    public int objectId;
    public int generation = 1;
    public int layerId;
    public int parentId = -1;
    public int childIndex;
    public int renderPath = SceneSemantics.RENDER_PATH_CANVAS;
    public int semanticRole = SceneSemantics.SCENE_ROLE_NONE;
    public int visualTraits;

    public int kind;
    public int contentKind = 1;
    public int guestViewId;
    public int guestSurfaceId;
    public boolean surfaceExternalActive;
    public int hostViewId;

    public final int[] bounds = new int[4];
    public final float[] matrix = new float[6];
    public final int[] clip = new int[4];
    public final int[] overscroll = new int[2];
    public float alpha = 1f;
    public float elevation;
    public float zOrder;
    public int backgroundColor;
    public int flags;

    public int drawResourceId;
    public int imageResourceId;
    public int backgroundResourceId;
    public int textSpanResourceId;
    public int guestImageResource;
    public int guestBackgroundResource;
    /** CompoundButton android:button drawable res id. */
    public int guestButtonResource;
    /** TextView compound drawables: [start, top, end, bottom] guest drawable res ids. */
    public final int[] compoundDrawableSide = new int[4];
    public int compoundDrawablePadding;
    public int compoundDrawableTint;
    public int imageScaleType;
    public int inputType;
    public int backgroundTint;
    public int textGravity;
    public int textMaxLines;
    public int textEllipsize = -1;
    public int textStyle;
    public float letterSpacing;
    public float lineSpacingExtra;
    public float lineSpacingMultiplier = 1f;
    public boolean includeFontPadding = true;
    public boolean navIcon;
    public boolean hasMenu;
    public boolean checked;
    public int numStars;
    public int progress;
    public int progressMax;
    public float rating;
    public int accentColor;
    public int iconTint;
    public int imageTint;
    public final int[] padding = new int[4];
    public String text = "";
    public float textSize;
    public int textColor;
    public String contentDescription = "";
    /** Diagnostics only. The host never selects behavior by class name. */
    public String className = "";
    public String subtitle = "";

    public int accessibilityRole;
    public int accessibilityImportance;
    public int accessibilityLiveRegion;
    public int accessibilityRangeType;
    public float accessibilityRangeMin;
    public float accessibilityRangeMax;
    public float accessibilityRangeCurrent;
    public int accessibilityCollectionKind;
    public int accessibilityCollectionSelectionMode;
    public int accessibilityCollectionFlags;
    public int accessibilityCollectionRows;
    public int accessibilityCollectionColumns;
    public int accessibilityCollectionRow;
    public int accessibilityCollectionColumn;
    public int accessibilityCollectionRowSpan;
    public int accessibilityCollectionColumnSpan;

    public int scrollAxis = SceneSemantics.SCROLL_AXIS_NONE;
    public int scrollState = SceneSemantics.SCROLL_STATE_IDLE;
    public int viewportOwner = SceneSemantics.VIEWPORT_OWNER_GUEST_VIEW;
    public final int[] scrollViewport = new int[2];
    public final int[] scrollContent = new int[2];
    public final int[] scrollOffset = new int[2];
    public final int[] scrollRange = new int[2];

    public int drawerSide = SceneSemantics.DRAWER_SIDE_START;
    public boolean drawerOpen;
    public float drawerProgress;
    public int drawerScrimColor = 0x99000000;
    public float drawerScrimAlpha = 0.6f;

    public final Map<Integer, SceneTypedProperty> typedProperties = new LinkedHashMap<>();

    /** Stable host-side diagnostic error flag; not part of the wire model. */
    public String adapterError;

    public int objectId() { return objectId; }
    public int processId() { return processId; }
    public int windowId() { return windowId; }
    public int generation() { return generation; }
    public int layerId() { return layerId; }
    public int parentId() { return parentId; }
    public int childIndex() { return childIndex; }
    public int guestViewId() { return guestViewId; }
    public int guestSurfaceId() { return guestSurfaceId; }
    public boolean surfaceExternalActive() { return surfaceExternalActive; }
    public int hostViewId() { return hostViewId; }
    public int kind() { return kind; }
    public int contentKind() { return contentKind; }
    public int renderPath() { return renderPath; }
    public int semanticRole() { return semanticRole; }
    public int visualTraits() { return visualTraits; }
    public int[] bounds() { return bounds; }
    public float[] matrix() { return matrix; }
    public int[] overscroll() { return overscroll; }
    public float alpha() { return alpha; }
    public int flags() { return flags; }
    public String text() { return text; }
    public String contentDescription() { return contentDescription; }
    public String className() { return className; }
    public int accessibilityRole() { return accessibilityRole; }
    public int accessibilityImportance() { return accessibilityImportance; }
    public int accessibilityLiveRegion() { return accessibilityLiveRegion; }
    public int accessibilityRangeType() { return accessibilityRangeType; }
    public float accessibilityRangeMin() { return accessibilityRangeMin; }
    public float accessibilityRangeMax() { return accessibilityRangeMax; }
    public float accessibilityRangeCurrent() { return accessibilityRangeCurrent; }
    public int accessibilityCollectionKind() { return accessibilityCollectionKind; }
    public int accessibilityCollectionSelectionMode() {
        return accessibilityCollectionSelectionMode;
    }
    public int accessibilityCollectionFlags() { return accessibilityCollectionFlags; }
    public int accessibilityCollectionRows() { return accessibilityCollectionRows; }
    public int accessibilityCollectionColumns() { return accessibilityCollectionColumns; }
    public int accessibilityCollectionRow() { return accessibilityCollectionRow; }
    public int accessibilityCollectionColumn() { return accessibilityCollectionColumn; }
    public int accessibilityCollectionRowSpan() { return accessibilityCollectionRowSpan; }
    public int accessibilityCollectionColumnSpan() {
        return accessibilityCollectionColumnSpan;
    }
    public int scrollAxis() { return scrollAxis; }
    public int viewportOwner() { return viewportOwner; }
    public int[] scrollRange() { return scrollRange; }
    public int[] scrollOffset() { return scrollOffset; }
    public int drawerSide() { return drawerSide; }
    public boolean drawerOpen() { return drawerOpen; }
    public float drawerProgress() { return drawerProgress; }

    /** DatePicker 展示模式（1 spinner / 2 calendar）；缺省 0。 */
    public int datePickerMode() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_DATE_PICKER_MODE);
        return property == null ? 0 : property.uint32Value();
    }

    /** TimePicker 展示模式（1 spinner / 2 clock）；缺省 0。 */
    public int timePickerMode() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_TIME_PICKER_MODE);
        return property == null ? 0 : property.uint32Value();
    }

    public int calendarStyleInt(int key) {
        SceneTypedProperty property = typedProperties.get(key);
        return property == null ? 0 : (int) property.uint32Value();
    }

    /** Switch 自定义 thumb drawable 资源 id。 */
    public int guestThumbResource() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_THUMB_DRAWABLE_RESOURCE);
        return property == null ? 0 : property.uint32Value();
    }

    /** Switch 自定义 track drawable 资源 id。 */
    public int guestTrackResource() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_TRACK_DRAWABLE_RESOURCE);
        return property == null ? 0 : property.uint32Value();
    }

    /** SearchView 默认图标态（iconifiedByDefault）；缺省 true。 */
    public boolean searchIconifiedByDefault() {
        SceneTypedProperty property = typedProperties.get(
                SceneSemantics.PROPERTY_KEY_SEARCH_ICONIFIED_BY_DEFAULT);
        return property == null || property.uint32Value() != 0;
    }

    public int platformWidget() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_PLATFORM_WIDGET);
        return property == null ? SceneSemantics.PLATFORM_WIDGET_NONE
                : property.uint32Value();
    }

    /** Host overlay bridge token for a PopupWindow/Dialog root; 0 for other nodes. */
    public int overlayToken() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_OVERLAY_TOKEN);
        return property == null ? 0 : property.uint32Value();
    }

    /** app-owned ViewGroup dispatchDraw 覆盖自绘命令流资源 id；0 = 无 overlay。 */
    public int overlayDrawResourceId() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_OVERLAY_DRAW);
        return property == null ? 0 : property.uint32Value();
    }

    /** View.onDrawForeground 自绘命令流资源 id；0 = 无前景自绘。 */
    public int foregroundDrawResourceId() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_FOREGROUND_DRAW);
        return property == null ? 0 : property.uint32Value();
    }

    /** View.mForeground Drawable 规格资源 id；0 = 无前景 Drawable 规格。 */
    public int foregroundSpecResourceId() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_FOREGROUND_SPEC);
        return property == null ? 0 : property.uint32Value();
    }

    /** guest WebSettings 语义位图（JS/DOM/wide/overview/zoom/images/gesture）。 */
    public int webViewSettings() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_WEBVIEW_SETTINGS);
        return property == null ? 32 : property.uint32Value();
    }

    public int webViewTextZoom() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_WEBVIEW_TEXT_ZOOM);
        return property == null ? 100 : property.uint32Value();
    }

    public String webViewUserAgent() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_WEBVIEW_USER_AGENT);
        return property == null ? "" : property.stringValue();
    }

    public int webViewScriptSeq() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_WEBVIEW_SCRIPT_SEQ);
        return property == null ? 0 : property.uint32Value();
    }

    public String webViewScript() {
        SceneTypedProperty property =
                typedProperties.get(SceneSemantics.PROPERTY_KEY_WEBVIEW_SCRIPT);
        return property == null ? "" : property.stringValue();
    }

    public boolean isVisible() {
        return (flags & SceneSemantics.FLAG_VISIBLE) != 0;
    }

    public boolean isClickable() {
        return (flags & SceneSemantics.FLAG_CLICKABLE) != 0;
    }

    public boolean isLongClickable() {
        return (flags & SceneSemantics.FLAG_LONG_CLICKABLE) != 0;
    }

    public boolean isFocusable() {
        return (flags & SceneSemantics.FLAG_FOCUSABLE) != 0;
    }

    public boolean isEditable() {
        return (flags & SceneSemantics.FLAG_EDITABLE) != 0;
    }

    public boolean isCanvasPath() {
        return renderPath == SceneSemantics.RENDER_PATH_CANVAS;
    }

    public boolean isHostViewPath() {
        return renderPath == SceneSemantics.RENDER_PATH_HOST_VIEW;
    }

    public boolean isPluginPath() {
        return renderPath == SceneSemantics.RENDER_PATH_PLUGIN;
    }
}
