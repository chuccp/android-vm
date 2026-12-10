package com.dexvm.host.legacy;

/** Wire constants mirrored from bridge/ui_bridge_protocol.h. */
final class UiBridgeProtocol {
    static final int MAGIC = 0x52424955;
    static final int VERSION = 1;

    static final int KIND_FULL = 1;
    static final int KIND_PATCH = 2;

    static final int PATCH_ADD = 1;
    static final int PATCH_REMOVE = 2;
    static final int PATCH_UPDATE = 3;

    static final int PROP_TEXT = 1;
    static final int PROP_VISIBILITY = 2;
    static final int PROP_BOUNDS = 3;
    static final int PROP_PADDING = 4;
    static final int PROP_TEXT_SIZE = 5;
    static final int PROP_TEXT_COLOR = 6;
    static final int PROP_BG_COLOR = 7;
    static final int PROP_ALPHA = 8;
    static final int PROP_SCROLL = 9;
    static final int PROP_MEASURED = 10;
    static final int PROP_LAYOUT_PARAMS = 11;
    static final int PROP_HAS_CLICK = 12;
    static final int PROP_TRANSLATION = 13;
    static final int PROP_GRAVITY = 14;
    static final int PROP_IMAGE_RESOURCE = 15;
    static final int PROP_IMAGE_BYTES = 16;
    static final int PROP_PROGRESS = 17;
    static final int PROP_VIDEO_PATH = 18;
    static final int PROP_VIDEO_SEEK = 19;
    static final int PROP_VIDEO_PLAYING = 20;
    static final int PROP_LAYOUT_GRAVITY = 21;
    static final int PROP_ORIENTATION = 22;
    static final int PROP_LAYOUT_MARGINS = 23;
    static final int PROP_LAYOUT_WEIGHT = 24;
    static final int PROP_LAYOUT_KIND = 25;
    static final int PROP_WINDOW_DIM = 26;
    static final int PROP_CHECKED = 27;
    static final int PROP_HAS_LONG_CLICK = 28;
    static final int PROP_RATING = 29;
    static final int PROP_NUM_STARS = 30;
    static final int PROP_DRAWER_OPEN = 31;
    static final int PROP_SUBTITLE = 32;
    static final int PROP_NAV_CLICK = 33;
    static final int PROP_MENU_ITEMS = 34;
    static final int PROP_SUGGESTIONS = 35;
    static final int PROP_DATE = 36;
    static final int PROP_TIME = 37;
    static final int PROP_WINDOW_POPUP_TOKEN = 38;
    static final int PROP_PAGER_ITEM = 39;
    static final int PROP_RADIO_CHECKED_ID = 40;
    static final int PROP_GRID_COLUMNS = 41;
    static final int PROP_HAS_ITEM_CLICK = 42;
    static final int PROP_ADAPTER_ITEMS = 43;
    static final int PROP_ADAPTER_SELECTION = 44;
    static final int PROP_BACKGROUND_RESOURCE = 45;
    static final int PROP_TEXT_STYLE = 46;
    static final int PROP_FONT_FAMILY = 47;
    static final int PROP_BACKGROUND_TINT = 48;
    static final int PROP_ACCENT_COLOR = 49;
    static final int PROP_NAV_ICON = 50;
    static final int PROP_BACKGROUND_DRAWABLE = 51;
    static final int PROP_FOCUSED = 52;
    static final int PROP_FOCUSABLE = 53;
    static final int PROP_SCALE = 54;
    static final int PROP_TEXT_SPANS = 55;
    static final int PROP_INCLUDE_FONT_PADDING = 56;
    static final int PROP_LINE_SPACING = 57;
    static final int PROP_LETTER_SPACING = 58;
    static final int PROP_IMAGE_PIXELS = 59;
    static final int PROP_IMAGE_SCALE_TYPE = 60;
    static final int PROP_IMAGE_RADII = 61;
    static final int PROP_CLIP_CHILDREN = 62;
    static final int PROP_NEXT_FOCUS_UP = 64;
    static final int PROP_NEXT_FOCUS_DOWN = 65;
    static final int PROP_NEXT_FOCUS_LEFT = 66;
    static final int PROP_NEXT_FOCUS_RIGHT = 67;
    static final int PROP_CUSTOM_DRAW = 68;
    static final int PROP_IS_VIEW_GROUP = 69;
    static final int PROP_ROTATION = 70;
    static final int PROP_ELEVATION = 71;
    static final int PROP_TRANSLATION_Z = 72;
    static final int PROP_ENABLED = 73;
    static final int PROP_SELECTED = 74;
    static final int PROP_ACTIVATED = 75;
    static final int PROP_CONTENT_DESCRIPTION = 76;
    static final int PROP_ACCESSIBILITY_IMPORTANCE = 77;
    static final int PROP_ACCESSIBILITY_LIVE_REGION = 78;
    static final int PROP_FITS_SYSTEM_WINDOWS = 79;
    static final int PROP_TEXT_CLOCK_TIME_ZONE = 80;
    static final int PROP_TEXT_CLOCK_FORMAT_24 = 81;
    static final int PROP_TEXT_CLOCK_FORMAT_12 = 82;
    static final int PROP_DISPLAYED_CHILD = 83;

    static final int TYPE_INT = 1;
    static final int TYPE_FLOAT = 2;
    static final int TYPE_BOOL = 3;
    static final int TYPE_STRING = 4;
    static final int TYPE_RECT = 5;
    static final int TYPE_POINT = 6;
    static final int TYPE_HANDLE = 7;
    static final int TYPE_BYTES = 8;

    private UiBridgeProtocol() {
    }
}
