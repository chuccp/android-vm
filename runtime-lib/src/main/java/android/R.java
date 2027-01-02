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

        public static final int layout_width = 16842996;
        public static final int layout_height = 16842997;
        public static final int layout_margin = 16842998;
        public static final int layout_marginLeft = 16842999;
        public static final int layout_marginTop = 16843000;
        public static final int layout_marginRight = 16843001;
        public static final int layout_marginBottom = 16843002;
        public static final int layout_gravity = 16842931;
        public static final int layout_weight = 16843137;
        public static final int layout_marginStart = 16843701;
        public static final int layout_marginEnd = 16843702;
        public static final int layout_marginHorizontal = 16844091;
        public static final int layout_marginVertical = 16844092;
        public static final int state_enabled = 16842910;
        public static final int state_focused = 16842908;
        public static final int state_selected = 16842913;
        public static final int state_activated = 16843518;
        public static final int state_pressed = 16842919;
        public static final int state_hovered = 16843623;
        public static final int state_checkable = 16842911;
        public static final int state_checked = 16842912;
        public static final int state_window_focused = 16842909;
        public static final int buttonStyle = 16842824;
        public static final int buttonStyleToggle = 16842827;
        public static final int background = 16842964;
        public static final int textAppearance = 16842804;
        public static final int textAppearanceButton = 16843271;
        public static final int textAllCaps = 16843660;
        public static final int textViewStyle = 16842884;
        public static final int textColor = 16842904;
        public static final int textColorTertiary = 16843282;
        public static final int editTextStyle = 16842862;
        public static final int colorControlNormal = 16843817;
    }

    public final class id {

        public static final int accessibilityActionContextClick = 16908348;
        public static final int accessibilityActionDragCancel = 16908375;
        public static final int accessibilityActionDragDrop = 16908374;
        public static final int accessibilityActionDragStart = 16908373;
        public static final int accessibilityActionHideTooltip = 16908357;
        public static final int accessibilityActionImeEnter = 16908372;
        public static final int accessibilityActionMoveWindow = 16908354;
        public static final int accessibilityActionPageDown = 16908359;
        public static final int accessibilityActionPageLeft = 16908360;
        public static final int accessibilityActionPageRight = 16908361;
        public static final int accessibilityActionPageUp = 16908358;
        public static final int accessibilityActionPressAndHold = 16908362;
        public static final int accessibilityActionScrollDown = 16908346;
        public static final int accessibilityActionScrollInDirection = 16908382;
        public static final int accessibilityActionScrollLeft = 16908345;
        public static final int accessibilityActionScrollRight = 16908347;
        public static final int accessibilityActionScrollToPosition = 16908343;
        public static final int accessibilityActionScrollUp = 16908344;
        public static final int accessibilityActionSetProgress = 16908349;
        public static final int accessibilityActionShowOnScreen = 16908342;
        public static final int accessibilityActionShowTextSuggestions = 16908376;
        public static final int accessibilityActionShowTooltip = 16908356;
        public static final int accessibilitySystemActionBack = 16908363;
        public static final int accessibilitySystemActionHome = 16908364;
        public static final int accessibilitySystemActionLockScreen = 16908370;
        public static final int accessibilitySystemActionNotifications = 16908366;
        public static final int accessibilitySystemActionPowerDialog = 16908368;
        public static final int accessibilitySystemActionQuickSettings = 16908367;
        public static final int accessibilitySystemActionRecents = 16908365;
        public static final int accessibilitySystemActionTakeScreenshot = 16908371;
        public static final int accessibilitySystemActionToggleSplitScreen = 16908369;
        public static final int addToDictionary = 16908330;
        public static final int autofill = 16908355;
        public static final int background = 16908288;
        public static final int bold = 16908379;
        public static final int button1 = 16908313;
        public static final int button2 = 16908314;
        public static final int button3 = 16908315;
        public static final int candidatesArea = 16908317;
        public static final int checkbox = 16908289;
        public static final int closeButton = 16908327;
        public static final int content = 16908290;
        public static final int copy = 16908321;
        public static final int copyUrl = 16908323;
        public static final int custom = 16908331;
        public static final int cut = 16908320;
        public static final int edit = 16908291;
        public static final int empty = 16908292;
        public static final int extractArea = 16908316;
        public static final int hint = 16908293;
        public static final int home = 16908332;
        public static final int icon = 16908294;
        public static final int icon1 = 16908295;
        public static final int icon2 = 16908296;
        public static final int icon_frame = 16908350;
        public static final int input = 16908297;
        public static final int inputArea = 16908318;
        public static final int inputExtractAccessories = 16908378;
        public static final int inputExtractAction = 16908377;
        public static final int inputExtractEditText = 16908325;
        public static final int italic = 16908380;
        public static final int keyboardView = 16908326;
        public static final int list = 16908298;
        public static final int list_container = 16908351;
        public static final int mask = 16908334;
        public static final int message = 16908299;
        public static final int navigationBarBackground = 16908336;
        public static final int paste = 16908322;
        public static final int pasteAsPlainText = 16908337;
        public static final int primary = 16908300;
        public static final int progress = 16908301;
        public static final int redo = 16908339;
        public static final int replaceText = 16908340;
        public static final int secondaryProgress = 16908303;
        public static final int selectAll = 16908319;
        public static final int selectTextMode = 16908333;
        public static final int selectedIcon = 16908302;
        public static final int shareText = 16908341;
        public static final int startSelectingText = 16908328;
        public static final int statusBarBackground = 16908335;
        public static final int stopSelectingText = 16908329;
        public static final int summary = 16908304;
        public static final int switchInputMethod = 16908324;
        public static final int switch_widget = 16908352;
        public static final int tabcontent = 16908305;
        public static final int tabhost = 16908306;
        public static final int tabs = 16908307;
        public static final int text1 = 16908308;
        public static final int text2 = 16908309;
        public static final int textAssist = 16908353;
        public static final int title = 16908310;
        public static final int toggle = 16908311;
        public static final int underline = 16908381;
        public static final int undo = 16908338;
        public static final int widget_frame = 16908312;

        public id() {
        }
    }
}
