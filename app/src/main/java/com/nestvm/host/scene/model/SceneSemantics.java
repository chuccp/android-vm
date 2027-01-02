package com.nestvm.host.scene.model;

/** SCN1 v12 semantic constants shared by the codec and the host runtime. */
public final class SceneSemantics {
    public static final int VERSION = 12;

    public static final int FLAG_VISIBLE = 1;
    public static final int FLAG_CLICKABLE = 1 << 1;
    public static final int FLAG_FOCUSABLE = 1 << 2;
    public static final int FLAG_CLIP_TO_BOUNDS = 1 << 3;
    public static final int FLAG_ENABLED = 1 << 4;
    public static final int FLAG_SELECTED = 1 << 5;
    public static final int FLAG_FOCUSED = 1 << 6;
    public static final int FLAG_EDITABLE = 1 << 7;
    public static final int FLAG_LONG_CLICKABLE = 1 << 8;
    public static final int FLAG_CHECKABLE = 1 << 9;
    public static final int FLAG_CHECKED = 1 << 10;
    public static final int FLAG_SELECTABLE = 1 << 11;

    public static final int NODE_GROUP = 1;
    public static final int NODE_DRAW = 2;
    public static final int NODE_TEXT = 3;
    public static final int NODE_IMAGE = 4;
    public static final int NODE_SURFACE = 5;
    public static final int NODE_EDITABLE = 6;
    public static final int NODE_PLUGIN = 7;
    public static final int NODE_HOST_VIEW = 8;

    public static final int CONTENT_GROUP = 1;
    public static final int CONTENT_DRAW = 2;
    public static final int CONTENT_TEXT = 3;
    public static final int CONTENT_IMAGE = 4;
    public static final int CONTENT_SURFACE = 5;
    public static final int CONTENT_CUSTOM = 6;

    public static final int ROLE_NONE = 0;
    public static final int ROLE_BUTTON = 1;
    public static final int ROLE_CHECK_BOX = 2;
    public static final int ROLE_RADIO_BUTTON = 3;
    public static final int ROLE_SWITCH = 4;
    public static final int ROLE_SEEK_BAR = 5;
    public static final int ROLE_RATING_BAR = 6;
    public static final int ROLE_PROGRESS_BAR = 7;
    public static final int ROLE_LIST = 8;
    public static final int ROLE_GRID = 9;
    public static final int ROLE_IMAGE = 10;
    public static final int ROLE_EDIT_TEXT = 11;
    public static final int ROLE_TOOLBAR = 12;
    public static final int ROLE_TAB = 13;

    public static final int RANGE_NONE = 0;
    public static final int RANGE_INT = 1;
    public static final int RANGE_FLOAT = 2;
    public static final int RANGE_PERCENT = 3;

    public static final int COLLECTION_NONE = 0;
    public static final int COLLECTION_LIST = 1;
    public static final int COLLECTION_GRID = 2;

    public static final int RENDER_PATH_CANVAS = 1;
    public static final int RENDER_PATH_HOST_VIEW = 2;
    public static final int RENDER_PATH_PLUGIN = 3;

    public static final int SCENE_ROLE_NONE = 0;
    public static final int SCENE_ROLE_CONTAINER = 1;
    public static final int SCENE_ROLE_TEXT_DISPLAY = 2;
    public static final int SCENE_ROLE_TEXT_EDITABLE = 3;
    public static final int SCENE_ROLE_ACTION_CLICK = 4;
    public static final int SCENE_ROLE_TOGGLE = 5;
    public static final int SCENE_ROLE_CHOICE = 6;
    public static final int SCENE_ROLE_RANGE = 7;
    public static final int SCENE_ROLE_COLLECTION = 8;
    public static final int SCENE_ROLE_SCROLLABLE = 9;
    public static final int SCENE_ROLE_DRAWER = 10;
    public static final int SCENE_ROLE_IMAGE = 11;
    public static final int SCENE_ROLE_MEDIA = 12;
    public static final int SCENE_ROLE_SURFACE = 13;
    public static final int SCENE_ROLE_WEB_CONTENT = 14;
    public static final int SCENE_ROLE_TOOLBAR = 15;
    public static final int SCENE_ROLE_DIALOG_ROOT = 16;
    public static final int SCENE_ROLE_POPUP_ROOT = 17;

    public static final int TRAIT_CLICKABLE = 1;
    public static final int TRAIT_LONG_CLICKABLE = 1 << 1;
    public static final int TRAIT_CHECKABLE = 1 << 2;
    public static final int TRAIT_SELECTABLE = 1 << 3;
    public static final int TRAIT_FOCUSABLE = 1 << 4;
    public static final int TRAIT_HORIZONTAL_SCROLL = 1 << 5;
    public static final int TRAIT_VERTICAL_SCROLL = 1 << 6;
    public static final int TRAIT_HAS_TEXT = 1 << 7;
    public static final int TRAIT_HAS_IMAGE = 1 << 8;
    public static final int TRAIT_HAS_MENU = 1 << 9;
    public static final int TRAIT_HAS_NAVIGATION = 1 << 10;

    public static final int LAYER_APP = 1;
    public static final int LAYER_POPUP = 2;
    public static final int LAYER_DIALOG = 3;
    public static final int LAYER_SYSTEM_OVERLAY = 4;

    public static final int TAP_POLICY_NONE = 0;
    public static final int TAP_POLICY_DISMISS = 1;
    public static final int TAP_POLICY_PASS_THROUGH = 2;

    public static final int SCROLL_AXIS_NONE = 0;
    public static final int SCROLL_AXIS_HORIZONTAL = 1;
    public static final int SCROLL_AXIS_VERTICAL = 2;

    public static final int SCROLL_STATE_IDLE = 0;
    public static final int SCROLL_STATE_DRAGGING = 1;
    public static final int SCROLL_STATE_SETTLING = 2;
    public static final int SCROLL_STATE_OVERSCROLLED = 3;

    public static final int VIEWPORT_OWNER_GUEST_VIEW = 1;
    public static final int VIEWPORT_OWNER_HOST_PLUGIN = 2;

    public static final int DRAWER_SIDE_START = 1;
    public static final int DRAWER_SIDE_END = 2;

    public static final int PROPERTY_TYPE_BOOL = 1;
    public static final int PROPERTY_TYPE_I32 = 2;
    public static final int PROPERTY_TYPE_U32 = 3;
    public static final int PROPERTY_TYPE_F32 = 4;
    public static final int PROPERTY_TYPE_STRING_UTF8 = 5;
    public static final int PROPERTY_TYPE_RECT_I32 = 6;
    public static final int PROPERTY_TYPE_POINT_I32 = 7;
    public static final int PROPERTY_TYPE_COLOR_ARGB = 8;
    public static final int PROPERTY_TYPE_BYTES = 9;
    public static final int PROPERTY_TYPE_NODE_REF = 10;
    public static final int PROPERTY_TYPE_RESOURCE_REF = 11;

    public static final int PROPERTY_KEY_PLATFORM_WIDGET = 1;
    public static final int PROPERTY_KEY_OVERLAY_TOKEN = 2;
    public static final int PROPERTY_KEY_HINT_TEXT = 3;
    public static final int PROPERTY_KEY_HINT_COLOR = 4;
    public static final int PROPERTY_KEY_CUSTOM_FONT = 5;
    /** kResourceRef — app-owned ViewGroup dispatchDraw overlay 绘制流资源 id。 */
    public static final int PROPERTY_KEY_OVERLAY_DRAW = 6;
    /** kU32 — guest WebSettings 语义位图。 */
    public static final int PROPERTY_KEY_WEBVIEW_SETTINGS = 7;
    /** kU32 — guest WebSettings.getTextZoom()。 */
    public static final int PROPERTY_KEY_WEBVIEW_TEXT_ZOOM = 8;
    /** kStringUtf8 — guest WebSettings.getUserAgentString()。 */
    public static final int PROPERTY_KEY_WEBVIEW_USER_AGENT = 9;
    /** kU32 — 待执行 JS 序号。 */
    public static final int PROPERTY_KEY_WEBVIEW_SCRIPT_SEQ = 10;
    /** kStringUtf8 — 最近一次待执行 JS 脚本。 */
    public static final int PROPERTY_KEY_WEBVIEW_SCRIPT = 11;
    /** kResourceRef — View.onDrawForeground 自绘命令流资源 id。 */
    public static final int PROPERTY_KEY_FOREGROUND_DRAW = 12;
    /** kResourceRef — View.mForeground Drawable 规格资源 id。 */
    public static final int PROPERTY_KEY_FOREGROUND_SPEC = 13;
    /** kU32 — 平台控件构造器补建的默认背景标记（宿主保留平台默认外观）。 */
    public static final int PROPERTY_KEY_PLATFORM_BACKGROUND = 14;
    /** kU32 — DatePicker 展示模式（1 spinner / 2 calendar）。 */
    public static final int PROPERTY_KEY_DATE_PICKER_MODE = 15;
    /** kU32 — TimePicker 展示模式（1 spinner / 2 clock）。 */
    public static final int PROPERTY_KEY_TIME_PICKER_MODE = 16;
    /** kU32 — Switch thumb drawable 资源 id。 */
    public static final int PROPERTY_KEY_THUMB_DRAWABLE_RESOURCE = 17;
    /** kU32 — Switch track drawable 资源 id。 */
    public static final int PROPERTY_KEY_TRACK_DRAWABLE_RESOURCE = 18;
    /** kU32 — SearchView iconifiedByDefault（0/1）。 */
    public static final int PROPERTY_KEY_SEARCH_ICONIFIED_BY_DEFAULT = 19;
    public static final int PROPERTY_KEY_CALENDAR_FIRST_DAY_OF_WEEK = 20;
    public static final int PROPERTY_KEY_CALENDAR_SHOW_WEEK_NUMBER = 21;
    public static final int PROPERTY_KEY_CALENDAR_SHOWN_WEEK_COUNT = 22;
    public static final int PROPERTY_KEY_CALENDAR_SELECTED_WEEK_BG = 23;
    public static final int PROPERTY_KEY_CALENDAR_FOCUSED_MONTH_COLOR = 24;
    public static final int PROPERTY_KEY_CALENDAR_UNFOCUSED_MONTH_COLOR = 25;
    public static final int PROPERTY_KEY_CALENDAR_SELECTED_DATE_BAR = 26;
    public static final int PROPERTY_KEY_CALENDAR_WEEK_DAY_COLOR = 27;

    public static final int PLATFORM_WIDGET_NONE = 0;
    public static final int PLATFORM_WIDGET_TEXT_VIEW = 1;
    public static final int PLATFORM_WIDGET_BUTTON = 2;
    public static final int PLATFORM_WIDGET_IMAGE_BUTTON = 3;
    public static final int PLATFORM_WIDGET_EDIT_TEXT = 4;
    public static final int PLATFORM_WIDGET_AUTO_COMPLETE = 5;
    public static final int PLATFORM_WIDGET_CHECK_BOX = 6;
    public static final int PLATFORM_WIDGET_RADIO_BUTTON = 7;
    public static final int PLATFORM_WIDGET_SWITCH = 8;
    public static final int PLATFORM_WIDGET_TOGGLE_BUTTON = 9;
    public static final int PLATFORM_WIDGET_CHECKED_TEXT_VIEW = 10;
    public static final int PLATFORM_WIDGET_SEEK_BAR = 11;
    public static final int PLATFORM_WIDGET_PROGRESS_BAR = 12;
    public static final int PLATFORM_WIDGET_RATING_BAR = 13;
    public static final int PLATFORM_WIDGET_DATE_PICKER = 14;
    public static final int PLATFORM_WIDGET_CALENDAR_VIEW = 15;
    public static final int PLATFORM_WIDGET_NUMBER_PICKER = 16;
    public static final int PLATFORM_WIDGET_SEARCH_VIEW = 17;
    public static final int PLATFORM_WIDGET_TOOLBAR = 18;
    public static final int PLATFORM_WIDGET_IMAGE_VIEW = 19;
    public static final int PLATFORM_WIDGET_WEB_VIEW = 20;
    public static final int PLATFORM_WIDGET_VIDEO_VIEW = 21;
    public static final int PLATFORM_WIDGET_TEXTURE_VIEW = 22;
    public static final int PLATFORM_WIDGET_SURFACE_VIEW = 23;
    public static final int PLATFORM_WIDGET_TIME_PICKER = 24;

    public static final int MAX_LAYERS = 32;
    public static final int MAX_NODES = 200_000;
    public static final int MAX_RESOURCES = 200_000;
    public static final int MAX_RESOURCE_BYTES = 192 * 1024 * 1024;
    public static final int MAX_STRING_BYTES = 1024 * 1024;
    public static final int MAX_PROPERTIES_PER_NODE = 4096;
    public static final int MAX_PROPERTY_BYTES = 1024 * 1024;

    public static String semanticRoleName(int role) {
        switch (role) {
            case SCENE_ROLE_CONTAINER: return "CONTAINER";
            case SCENE_ROLE_TEXT_DISPLAY: return "TEXT_DISPLAY";
            case SCENE_ROLE_TEXT_EDITABLE: return "TEXT_EDITABLE";
            case SCENE_ROLE_ACTION_CLICK: return "ACTION_CLICK";
            case SCENE_ROLE_TOGGLE: return "TOGGLE";
            case SCENE_ROLE_CHOICE: return "CHOICE";
            case SCENE_ROLE_RANGE: return "RANGE";
            case SCENE_ROLE_COLLECTION: return "COLLECTION";
            case SCENE_ROLE_SCROLLABLE: return "SCROLLABLE";
            case SCENE_ROLE_DRAWER: return "DRAWER";
            case SCENE_ROLE_IMAGE: return "IMAGE";
            case SCENE_ROLE_MEDIA: return "MEDIA";
            case SCENE_ROLE_SURFACE: return "SURFACE";
            case SCENE_ROLE_WEB_CONTENT: return "WEB_CONTENT";
            case SCENE_ROLE_TOOLBAR: return "TOOLBAR";
            case SCENE_ROLE_DIALOG_ROOT: return "DIALOG_ROOT";
            case SCENE_ROLE_POPUP_ROOT: return "POPUP_ROOT";
            default: return "NONE";
        }
    }

    public static String renderPathName(int path) {
        switch (path) {
            case RENDER_PATH_CANVAS: return "CANVAS";
            case RENDER_PATH_HOST_VIEW: return "HOST_VIEW";
            case RENDER_PATH_PLUGIN: return "PLUGIN";
            default: return "UNKNOWN";
        }
    }

    private SceneSemantics() {
    }
}
