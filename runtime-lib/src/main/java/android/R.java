package android;

/**
 * Guest 侧 framework R 的最小子集（lib owner）。
 *
 * <p>只保留本 VM 会真正用到的状态属性常量，取值与 AOSP 一致——lib 的
 * {@code View.getDrawableState} 用的是 AOSP 字面量（selected=16842913 等），
 * 两边必须同值，StateListDrawable 才能匹配到正确的条目。
 */
public final class R {

    private R() {
    }

    public static final class attr {

        private attr() {
        }

        public static final int state_enabled = 16842910;
        public static final int state_focused = 16842908;
        public static final int state_selected = 16842913;
        public static final int state_activated = 16843518;
        public static final int state_pressed = 16842919;
        public static final int state_hovered = 16843623;
        public static final int state_checkable = 16842911;
        public static final int state_checked = 16842912;
        public static final int state_window_focused = 16842909;
    }
}
