package com.dexvm.host.legacy;

import com.dexvm.host.R;
import com.dexvm.host.scene.ApkDrawableLoader;
import com.dexvm.host.scene.HostGuestCanvasDrawable;
import com.dexvm.host.scene.UiBridgeMediaResolver;

import static com.dexvm.host.legacy.UiBridgeProtocol.KIND_FULL;
import static com.dexvm.host.legacy.UiBridgeProtocol.KIND_PATCH;
import static com.dexvm.host.legacy.UiBridgeProtocol.MAGIC;
import static com.dexvm.host.legacy.UiBridgeProtocol.PATCH_ADD;
import static com.dexvm.host.legacy.UiBridgeProtocol.PATCH_REMOVE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PATCH_UPDATE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ALPHA;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ADAPTER_ITEMS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ADAPTER_SELECTION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ACCENT_COLOR;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ACCESSIBILITY_IMPORTANCE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ACCESSIBILITY_LIVE_REGION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ACTIVATED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_BACKGROUND_RESOURCE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_BACKGROUND_DRAWABLE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_BACKGROUND_TINT;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_BG_COLOR;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_BOUNDS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_CHECKED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_CLIP_CHILDREN;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_CONTENT_DESCRIPTION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_DATE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_DRAWER_OPEN;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_DISPLAYED_CHILD;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ELEVATION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ENABLED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_FONT_FAMILY;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_FOCUSABLE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_FITS_SYSTEM_WINDOWS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_FOCUSED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_GRAVITY;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_HAS_CLICK;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_HAS_ITEM_CLICK;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_HAS_LONG_CLICK;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_GRID_COLUMNS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_IMAGE_BYTES;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_IMAGE_PIXELS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_IMAGE_RESOURCE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_IMAGE_RADII;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_IMAGE_SCALE_TYPE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_INCLUDE_FONT_PADDING;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LAYOUT_GRAVITY;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LAYOUT_MARGINS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LAYOUT_PARAMS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LAYOUT_WEIGHT;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LETTER_SPACING;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_LINE_SPACING;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_MEASURED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_MENU_ITEMS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NAV_CLICK;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NEXT_FOCUS_DOWN;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NEXT_FOCUS_LEFT;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NEXT_FOCUS_RIGHT;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NEXT_FOCUS_UP;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NAV_ICON;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_NUM_STARS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ORIENTATION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_PAGER_ITEM;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_PADDING;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_PROGRESS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_RATING;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_RADIO_CHECKED_ID;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_ROTATION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_SCALE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_SCROLL;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_SELECTED;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_SUBTITLE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_CUSTOM_DRAW;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_SUGGESTIONS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_COLOR;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_CLOCK_FORMAT_12;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_CLOCK_FORMAT_24;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_CLOCK_TIME_ZONE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_SIZE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_STYLE;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TEXT_SPANS;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TIME;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TRANSLATION;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_TRANSLATION_Z;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_VIDEO_PATH;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_VIDEO_PLAYING;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_VIDEO_SEEK;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_VISIBILITY;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_WINDOW_DIM;
import static com.dexvm.host.legacy.UiBridgeProtocol.PROP_WINDOW_POPUP_TOKEN;
import static com.dexvm.host.legacy.UiBridgeProtocol.VERSION;

import com.dexvm.host.legacy.UiBridgeModels.Node;
import com.dexvm.host.legacy.UiBridgeModels.PatchOp;
import com.dexvm.host.legacy.UiBridgeModels.Prop;

import android.content.Context;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.ColorFilter;
import android.graphics.PixelFormat;
import android.graphics.Rect;
import android.content.res.ColorStateList;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.Drawable;
import android.graphics.drawable.GradientDrawable;
import android.text.SpannableString;
import android.text.Spanned;
import android.text.style.BackgroundColorSpan;
import android.text.style.ForegroundColorSpan;
import android.text.style.RelativeSizeSpan;
import android.text.style.StrikethroughSpan;
import android.text.style.StyleSpan;
import android.text.style.TypefaceSpan;
import android.graphics.Typeface;
import android.text.Editable;
import android.text.TextWatcher;
import android.util.Log;
import android.util.TypedValue;
import android.view.Gravity;
import android.view.Menu;
import android.view.ContextThemeWrapper;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ArrayAdapter;
import android.widget.AdapterView;
import android.widget.AutoCompleteTextView;
import android.widget.Button;
import android.widget.CalendarView;
import android.widget.CheckBox;
import android.widget.CheckedTextView;
import android.widget.CompoundButton;
import android.widget.DatePicker;
import android.widget.EditText;
import android.widget.HorizontalScrollView;
import android.widget.ImageView;
import android.widget.LinearLayout;
import android.widget.NumberPicker;
import android.widget.ProgressBar;
import android.widget.RadioButton;
import android.widget.RatingBar;
import android.widget.SearchView;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.Switch;
import android.widget.TextView;
import android.widget.TimePicker;
import android.widget.ToggleButton;
import android.widget.VideoView;
import android.webkit.WebView;

import androidx.core.view.GravityCompat;

import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.HashMap;
import java.util.HashSet;
import java.util.IdentityHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/**
 * UI 桥接 P1 宿主物化器：桥轨 View 树 envelope（ViewSnapshot/ViewPatch + draw
 * 命令流，线格式镜像 bridge/ui_bridge_protocol.h）-> 真 android.view.View 树
 * （TextView/ImageView/LinearLayout/ViewGroup -> HWUI 出画）。
 *
 * <p>结构保真口径：guest 布局引擎（framework/render.cc traversal）产出的 bounds
 * 为绝对坐标——物化容器按 bounds 绝对摆放子 View（不重跑宿主 measure 语义），
 * 文本/颜色等字段态直接映射宿主控件（像素不作金样，随宿主渲染器漂移）。
 * 属性 patch 增量应用（Update/加减节点）；点击回灌：宿主点击 -> viewId ->
 * guest listener 注入。
 *
 * <p>通用 framework 桥接形态：本解析面对 HostHandle/PropValue 泛型编码（kind
 * 扩展后续 Context 服务/Window/资源对象复用）；P1 只物化 kind=View。
 */
public final class UiBridgeMaterializer {
    private static final String TAG = "DexVmUiBridge";

    /** Stable, MCP-friendly view snapshot derived from the materialized tree. */
    static final class UiNodeSnapshot {
        int objectId;
        int parentId;
        int guestViewId;
        String className = "";
        String text = "";
        String contentDescription = "";
        final Rect bounds = new Rect();
        final List<Integer> children = new ArrayList<>();
        boolean visible = true;
        boolean clickable;
        boolean longClickable;
        boolean focusable;
        boolean focused;
        boolean enabled = true;
        boolean checkable;
        boolean checked;
        boolean selected;
    }

    // ---- 状态 ----

    private final Context context;
    private final GuestInputPort input;
    private final Map<Integer, View> views = new HashMap<>(); // object_id -> host View
    private final Map<Integer, Node> nodes = new HashMap<>();
    // guest traversal 已产出有效绝对几何的节点；其余节点交给宿主 measure/layout
    // （视图层已桥接：宿主真 View 自量，guest 只提供结构与字段态）。
    private final Map<View, Boolean> absoluteViews = new IdentityHashMap<>();
    private final Map<View, Integer> childGravity = new IdentityHashMap<>();
    private final Map<View, Float> childWeight = new IdentityHashMap<>();
    // 交互回灌挂接面：TextWatcher / SeekBar listener / long-click 只装一次。
    private final Set<View> textWatchersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> seekListenersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> longClickInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> ratingListenersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> drawerListenersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    // 快照回写 drawer 开合时抑制手势回灌（避免 host->guest 回声）。
    private final Set<View> suppressDrawerEvents =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    // 快照已驱动到的宿主开合态：动画结束后的 onDrawerOpened/Closed 回声据此丢弃。
    private final Map<View, Boolean> drawerLastApplied = new IdentityHashMap<>();
    // Toolbar 导航按钮/菜单项重建（按快照属性增量应用，避免重复挂接）。
    private final Set<View> toolbarNavInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> toolbarMenuListenersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Map<View, String> appliedToolbarMenu = new IdentityHashMap<>();
    // AutoCompleteTextView：建议项/适配器只在内容变化时重建。
    private final Map<View, String> appliedSuggestions = new IdentityHashMap<>();
    // DatePicker/TimePicker：宿主控件改动回灌 + 快照回写回声抑制。
    private final Set<View> dateListenersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> suppressDateEvents =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> timeListenersInstalled =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    private final Set<View> suppressTimeEvents =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    // 快照回写 rating 时抑制回调（避免 host->guest 回声）。
    private final Set<View> suppressRatingEvents =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    // 快照回写文本时抑制 TextWatcher 回灌（避免 host->guest 回声）。
    private final Set<View> suppressTextEvents =
            Collections.newSetFromMap(new IdentityHashMap<View, Boolean>());
    // 宿主刚键入、guest 尚未追平的文本（uptime 毫秒）。在途旧 patch 不得覆盖
    // 宿主输入——否则会清掉刚键入的字符并关闭 AutoCompleteTextView 下拉。
    private final Map<View, Long> pendingHostEdits = new IdentityHashMap<>();
    private final Map<View, Integer> appliedBackgroundTint = new IdentityHashMap<>();
    private View root;
    // Dialog 叠加层：窗口根（parentId 无父）出现时，用一个 wrapper 托管
    // Activity 根 + scrim + 窗口内容根；Dialog 对象本身不出 guest。
    private UiBridgeHostLayouts.Frame overlayWrapper;
    private final Map<Integer, View> dialogScrims = new HashMap<>();
    private int dirtyCount = 0;
    // guest APK 资源 drawable 装载（XML vector / bitmap；ImageDrawable 物化）。
    private ApkDrawableLoader drawableLoader;
    private final Map<Integer, String> appliedVideoPath = new HashMap<>();
    private final Map<View, String> appliedWebContent = new IdentityHashMap<>();
    private final Map<View, byte[]> appliedGuestDraws = new IdentityHashMap<>();
    private UiBridgeMediaResolver mediaResolver;

    public UiBridgeMaterializer(Context context) {
        this(context, NativeGuestInput.INSTANCE);
    }

    UiBridgeMaterializer(Context context, GuestInputPort input) {
        // guest DisplayMetrics 固定 320dpi（framework_resources_theme.cc），宿主模拟器约
        // 420dpi；不覆盖会让 Switch/Button/EditText 等宿主控件按宿主密度
        // 自量，比 guest 布局大约 30%。物化控件统一用 guest 密度出画。
        Configuration cfg = new Configuration(context.getResources().getConfiguration());
        cfg.densityDpi = 320;
        this.context = new ContextThemeWrapper(
                context.createConfigurationContext(cfg), R.style.GuestUiTheme);
        this.input = input;
    }

    /** 目标 APK 路径（VideoView 的 android.resource:// 源从 APK 抽包真播放）。 */
    public void setApkPath(String path) {
        this.mediaResolver = path != null ? new UiBridgeMediaResolver(this.context, path) : null;
        if (drawableLoader != null) drawableLoader.close();
        this.drawableLoader = path != null ? new ApkDrawableLoader(context, path) : null;
    }

    /** Detach the materialized tree and release media/resource state owned by it. */
    public void close() {
        stopVideos(root);
        if (root != null && root.getParent() instanceof ViewGroup) {
            ((ViewGroup) root.getParent()).removeView(root);
        }
        views.clear();
        nodes.clear();
        absoluteViews.clear();
        childGravity.clear();
        childWeight.clear();
        textWatchersInstalled.clear();
        seekListenersInstalled.clear();
        longClickInstalled.clear();
        ratingListenersInstalled.clear();
        drawerListenersInstalled.clear();
        suppressDrawerEvents.clear();
        drawerLastApplied.clear();
        toolbarNavInstalled.clear();
        toolbarMenuListenersInstalled.clear();
        appliedToolbarMenu.clear();
        appliedSuggestions.clear();
        dateListenersInstalled.clear();
        suppressDateEvents.clear();
        timeListenersInstalled.clear();
        suppressTimeEvents.clear();
        suppressRatingEvents.clear();
        suppressTextEvents.clear();
        pendingHostEdits.clear();
        appliedBackgroundTint.clear();
        appliedGuestDraws.clear();
        dialogScrims.clear();
        appliedVideoPath.clear();
        overlayWrapper = null;
        dirtyCount = 0;
        root = null;
        if (drawableLoader != null) {
            drawableLoader.close();
            drawableLoader = null;
        }
        mediaResolver = null;
    }

    private static void stopVideos(View view) {
        if (view == null) return;
        if (view instanceof VideoView) {
            ((VideoView) view).stopPlayback();
        }
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = group.getChildCount() - 1; i >= 0; i--) {
                stopVideos(group.getChildAt(i));
            }
        }
    }

    /**
     * 按 guest mId 寻址宿主物化 View（弹层锚点解析：PopupMenu 以 guest 锚点
     * 视图的 mId 定位宿主真视图）。找不到返回 null。
     */
    public View findViewByGuestId(int guestViewId) {
        if (guestViewId == 0 || guestViewId == -1) return null;
        for (Map.Entry<Integer, View> e : views.entrySet()) {
            Node n = nodes.get(e.getKey());
            if (n != null && n.guestViewId == guestViewId) return e.getValue();
        }
        return null;
    }

    /** Snapshot all materialized nodes in guest logical coordinates. */
    List<UiNodeSnapshot> snapshotNodes() {
        List<UiNodeSnapshot> result = new ArrayList<>();
        if (root == null) return result;
        int[] rootLocation = new int[2];
        root.getLocationInWindow(rootLocation);
        List<Node> roots = new ArrayList<>();
        for (Node node : nodes.values()) {
            if (!nodes.containsKey(node.parentId)) roots.add(node);
        }
        roots.sort((left, right) -> {
            int order = Integer.compare(left.childIndex, right.childIndex);
            return order != 0 ? order : Integer.compare(left.objectId, right.objectId);
        });
        Set<Integer> visited = new HashSet<>();
        for (Node node : roots) {
            appendSnapshotNode(node, rootLocation, result, visited);
        }
        List<Node> remaining = new ArrayList<>();
        for (Node node : nodes.values()) {
            if (!visited.contains(node.objectId)) remaining.add(node);
        }
        remaining.sort((left, right) -> Integer.compare(left.objectId, right.objectId));
        for (Node node : remaining) {
            appendSnapshotNode(node, rootLocation, result, visited);
        }
        return result;
    }

    private void appendSnapshotNode(Node node, int[] rootLocation,
                                    List<UiNodeSnapshot> result, Set<Integer> visited) {
        if (!visited.add(node.objectId)) return;
        View view = views.get(node.objectId);
        if (view == null) return;
        UiNodeSnapshot out = new UiNodeSnapshot();
        out.objectId = node.objectId;
        out.parentId = node.parentId;
        out.guestViewId = node.guestViewId;
        out.className = node.className == null ? "" : node.className;
        out.children.addAll(node.children);
        out.visible = view.isShown() && view.getAlpha() > 0f;
        out.clickable = view.hasOnClickListeners()
                || hasInt(node.prop(PROP_HAS_CLICK), false)
                || hasInt(node.prop(PROP_HAS_ITEM_CLICK), false);
        out.longClickable = view.isLongClickable()
                || hasInt(node.prop(PROP_HAS_LONG_CLICK), false);
        out.focusable = view.isFocusable() || hasInt(node.prop(PROP_FOCUSABLE), false);
        out.focused = view.isFocused() || hasInt(node.prop(PROP_FOCUSED), false);
        out.enabled = view.isEnabled() && !hasExplicitFalse(node.prop(PROP_ENABLED));
        out.selected = view.isSelected() || hasInt(node.prop(PROP_SELECTED), false);
        out.checkable = view instanceof android.widget.Checkable;
        out.checked = out.checkable
                ? ((android.widget.Checkable) view).isChecked()
                : hasInt(node.prop(PROP_CHECKED), false);

        Prop text = node.prop(PROP_TEXT);
        if (text != null && text.s != null) out.text = text.s;
        else if (view instanceof TextView) out.text = ((TextView) view).getText().toString();
        Prop description = node.prop(PROP_CONTENT_DESCRIPTION);
        if (description != null && description.s != null) {
            out.contentDescription = description.s;
        } else if (view.getContentDescription() != null) {
            out.contentDescription = view.getContentDescription().toString();
        }

        Prop bounds = node.prop(PROP_BOUNDS);
        if (bounds != null && bounds.rect[2] > bounds.rect[0]
                && bounds.rect[3] > bounds.rect[1]) {
            out.bounds.set(bounds.rect[0], bounds.rect[1],
                    bounds.rect[2], bounds.rect[3]);
        } else {
            int[] location = new int[2];
            view.getLocationInWindow(location);
            float scaleX = 1f;
            float scaleY = 1f;
            if (root.getParent() instanceof View) {
                View hostSurface = (View) root.getParent();
                scaleX = Math.max(0.01f, hostSurface.getScaleX());
                scaleY = Math.max(0.01f, hostSurface.getScaleY());
            }
            int left = Math.round((location[0] - rootLocation[0]) / scaleX);
            int top = Math.round((location[1] - rootLocation[1]) / scaleY);
            out.bounds.set(left, top,
                    left + view.getWidth(), top + view.getHeight());
        }
        result.add(out);
        for (Integer childId : node.children) {
            Node child = nodes.get(childId);
            if (child != null) appendSnapshotNode(child, rootLocation, result, visited);
        }
    }

    private static boolean hasInt(Prop prop, boolean fallback) {
        return prop == null ? fallback : prop.asInt() != 0;
    }

    private static boolean hasExplicitFalse(Prop prop) {
        return prop != null && prop.asInt() == 0;
    }

    /** 全量/增量 envelope 应用 -> 物化（增量为 patch 时就地更新现有树）。 */
    public View apply(byte[] envelope) {
        if (envelope == null || envelope.length < 20) {
            throw new IllegalStateException("ui-bridge: empty/short envelope");
        }
        ByteBuffer buf = ByteBuffer.wrap(envelope).order(ByteOrder.LITTLE_ENDIAN);
        int magic = buf.getInt();
        int version = buf.getShort() & 0xFFFF;
        int kind = buf.get() & 0xFF;
        buf.get(); // reserved
        int revision = buf.getInt();
        int snapshotBytes = buf.getInt();
        int drawBytes = buf.getInt();
        if (magic != MAGIC || version != VERSION) {
            throw new IllegalStateException("ui-bridge: bad magic/version " + Integer.toHexString(magic));
        }
        int snapshotEnd = buf.position() + snapshotBytes;
        if (snapshotEnd + drawBytes != envelope.length) {
            throw new IllegalStateException("ui-bridge: segment length mismatch");
        }

        boolean patch = kind == KIND_PATCH;
        int nodeCount;

        if (kind == KIND_FULL) {
            List<Node> list = UiBridgeEnvelopeParser.parseFull(buf);
            nodeCount = list.size();
            rebuild(list);
        } else if (kind == KIND_PATCH) {
            List<PatchOp> ops = UiBridgeEnvelopeParser.parsePatch(buf);
            nodeCount = views.size();
            dirtyCount += ops.size();
            applyOps(ops);
        } else {
            throw new IllegalStateException("ui-bridge: unknown kind " + kind);
        }

        buf.position(snapshotEnd);
        int drawCommands = UiBridgeEnvelopeParser.countDrawCommands(buf, drawBytes);
        UiBridgeDiagnostics.logApplied(TAG, revision, patch, nodeCount, drawCommands,
                dirtyCount, root, nodes, views);
        final View activeRoot = root;
        activeRoot.post(() -> {
            if (activeRoot.findFocus() == null) {
                View guestFocused = findSelectedFocusable(activeRoot);
                if (guestFocused != null) guestFocused.requestFocus();
            }
        });
        return root;
    }

    // ---- 全量重建 ----

    private void rebuild(List<Node> list) {
        // 清旧树
        for (View v : views.values()) {
            if (v instanceof GuestChildContainer) {
                ((GuestChildContainer) v).clearGuestChildren();
            }
        }
        for (View v : views.values()) {
            if (v.getParent() instanceof ViewGroup) {
                ((ViewGroup) v.getParent()).removeView(v);
            }
        }
        views.clear();
        nodes.clear();
        absoluteViews.clear();
        childGravity.clear();
        childWeight.clear();
        appliedVideoPath.clear();
        appliedWebContent.clear();
        dialogScrims.clear();
        overlayWrapper = null;
        root = null;

        Map<Integer, List<Node>> kids = new HashMap<>();
        List<Node> roots = new ArrayList<>();
        for (Node n : list) {
            nodes.put(n.objectId, n);
            n.children.clear();
        }
        for (Node n : list) {
            if (nodes.containsKey(n.parentId)) {
                List<Node> bucket = kids.get(n.parentId);
                if (bucket == null) {
                    bucket = new ArrayList<>();
                    kids.put(n.parentId, bucket);
                }
                bucket.add(n);
            } else {
                roots.add(n);
            }
        }
        for (Map.Entry<Integer, List<Node>> e : kids.entrySet()) {
            List<Node> bucket = e.getValue();
            bucket.sort((a, b) -> Integer.compare(a.childIndex, b.childIndex));
            for (Node c : bucket) nodes.get(e.getKey()).children.add(c.objectId);
        }
        roots.sort((a, b) -> Integer.compare(a.childIndex, b.childIndex));
        if (roots.isEmpty()) {
            throw new IllegalStateException("ui-bridge: snapshot has no root");
        }
        if (roots.size() == 1 && roots.get(0).prop(PROP_WINDOW_DIM) == null) {
            root = materializeTree(roots.get(0));
        } else {
            root = materializeMultiRoot(roots);
        }
        final View initialRoot = root;
        // Guest 首帧前会动态补 UID 行和适配器内容；第一轮 layout 完成后宿主
        // ScrollView 可能按旧内容重新校正焦点，留下非零启动滚动偏移。全量树
        // 落地后再归零一次，使初始画面与 guest mScrollY=0 一致。
        root.postDelayed(() -> {
            View guestFocused = findSelectedFocusable(initialRoot);
            if (guestFocused != null && !guestFocused.hasFocus()) {
                guestFocused.requestFocus();
            }
            resetInitialScrollPositions(initialRoot);
        }, 350);
    }

    private static View findSelectedFocusable(View view) {
        if (view == null) return null;
        if (view.isSelected() && view.isFocusable()) return view;
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                View found = findSelectedFocusable(group.getChildAt(i));
                if (found != null) return found;
            }
        }
        return null;
    }

    private View materializeTree(Node node) {
        View v = materializeLeaf(node);
        views.put(node.objectId, v);
        if (isOpaqueHostControl(node)) return v;
        for (int childId : node.children) {
            Node child = nodes.get(childId);
            if (child == null) continue;
            View cv = materializeTree(child);
            attach(v, cv, child, node);
        }
        if (v instanceof android.widget.TextSwitcher
                || v instanceof android.widget.ImageSwitcher
                || v instanceof android.widget.ViewFlipper) {
            android.widget.ViewAnimator animator = (android.widget.ViewAnimator) v;
            Prop displayedChild = node.prop(PROP_DISPLAYED_CHILD);
            if (displayedChild != null) {
                animator.setDisplayedChild(displayedChild.asInt());
            } else {
                for (int i = 0; i < animator.getChildCount(); i++) {
                    if (animator.getChildAt(i).getVisibility() == View.VISIBLE) {
                        if (animator.getDisplayedChild() != i) {
                            animator.setDisplayedChild(i);
                        }
                        break;
                    }
                }
            }
        }
        applyRequiredHeight(v);
        return v;
    }

    private static void applyRequiredHeight(View view) {
        if (!(view instanceof ViewGroup)) return;
        ViewGroup group = (ViewGroup) view;
        int required = group.getPaddingTop() + group.getPaddingBottom();
        int used = group.getPaddingTop();
        boolean vertical = group instanceof LinearLayout
                && ((LinearLayout) group).getOrientation() == LinearLayout.VERTICAL;
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            if (child.getVisibility() == View.GONE) continue;
            ViewGroup.LayoutParams params = child.getLayoutParams();
            int childHeight = params != null ? params.height : 0;
            if (childHeight <= 0) childHeight = child.getMinimumHeight();
            if (childHeight <= 0) continue;
            int top = params instanceof ViewGroup.MarginLayoutParams
                    ? ((ViewGroup.MarginLayoutParams) params).topMargin : 0;
            int bottom = params instanceof ViewGroup.MarginLayoutParams
                    ? ((ViewGroup.MarginLayoutParams) params).bottomMargin : 0;
            if (vertical) {
                used += top + childHeight + bottom;
                required = Math.max(required, used + group.getPaddingBottom());
            } else {
                required = Math.max(required, top + childHeight + bottom);
            }
        }
        group.setMinimumHeight(Math.max(group.getMinimumHeight(), required));
    }

    private static boolean isOpaqueHostControl(Node node) {
        if (node.className == null) return false;
        return node.className.endsWith("SearchView")
                || node.className.endsWith("NumberPicker")
                || node.className.endsWith("CalendarView")
                || node.className.endsWith("StackView")
                || node.className.endsWith("WebView");
    }

    private static void resetInitialScrollPositions(View view) {
        if (view instanceof ScrollView) {
            ((ScrollView) view).scrollTo(0, 0);
        }
        if (view instanceof ViewGroup) {
            ViewGroup group = (ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); i++) {
                resetInitialScrollPositions(group.getChildAt(i));
            }
        }
    }

    private static int scrollContentWidth(Node node) {
        Prop bounds = node.prop(PROP_BOUNDS);
        int width = bounds == null ? 0 : bounds.rect[2] - bounds.rect[0];
        Prop measured = node.prop(PROP_MEASURED);
        if (width <= 0 && measured != null) width = measured.rect[0];
        Prop layoutParams = node.prop(PROP_LAYOUT_PARAMS);
        if (width <= 0 && layoutParams != null && layoutParams.rect[0] > 0) {
            width = layoutParams.rect[0];
        }
        return width;
    }

    private static int scrollContentHeight(Node node) {
        Prop bounds = node.prop(PROP_BOUNDS);
        int height = bounds == null ? 0 : bounds.rect[3] - bounds.rect[1];
        Prop measured = node.prop(PROP_MEASURED);
        if (height <= 0 && measured != null) height = measured.rect[1];
        Prop layoutParams = node.prop(PROP_LAYOUT_PARAMS);
        if (height <= 0 && layoutParams != null && layoutParams.rect[1] > 0) {
            height = layoutParams.rect[1];
        }
        return height;
    }

    /** 多根快照（Activity 根 + Dialog/PopupWindow 窗口根）：wrapper 托管叠加层。 */
    private View materializeMultiRoot(List<Node> roots) {
        UiBridgeHostLayouts.Frame wrapper = newFrameLayout(context);
        overlayWrapper = wrapper;
        for (Node r : roots) {
            Prop dim = r.prop(PROP_WINDOW_DIM);
            if (dim != null && dim.f > 0f) {
                View scrim = makeScrim(dim.f);
                dialogScrims.put(r.objectId, scrim);
                wrapper.addView(scrim, new ViewGroup.MarginLayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT));
            }
            Prop popup = r.prop(PROP_WINDOW_POPUP_TOKEN);
            if (popup != null && popup.asInt() > 0) {
                View dismissLayer = makePopupDismissLayer(popup.asInt());
                dialogScrims.put(r.objectId, dismissLayer);
                wrapper.addView(dismissLayer, new ViewGroup.MarginLayoutParams(
                        ViewGroup.LayoutParams.MATCH_PARENT,
                        ViewGroup.LayoutParams.MATCH_PARENT));
            }
            View v = materializeTree(r);
            if (popup != null && popup.asInt() > 0) {
                // 浮层卡片：elevation 投影，与宿主真 PopupWindow 视觉对齐。
                v.setElevation(dpToPx(8));
            }
            wrapper.addView(v, absoluteLayoutParams(r));
        }
        return wrapper;
    }

    /** Dialog dim 遮罩：可点击但无 guest 动作，只消费窗口外触摸（防穿透）。 */
    private View makeScrim(float dim) {
        View scrim = new View(context);
        int alpha = Math.max(0, Math.min(255, Math.round(dim * 255f)));
        scrim.setBackgroundColor(alpha << 24);
        scrim.setClickable(true);
        scrim.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) { }
        });
        return scrim;
    }

    /**
     * PopupWindow 外点关闭层：透明全屏可点击（浮层卡片之下的兄弟节点），
     * 点击经 nativeDispatchPopupEvent(token, 1, 0) 回灌 guest OnDismissListener。
     */
    private View makePopupDismissLayer(final int token) {
        View layer = new View(context);
        layer.setBackgroundColor(0x00000000);
        layer.setClickable(true);
        layer.setOnClickListener(new View.OnClickListener() {
            @Override public void onClick(View v) {
                String status;
                try {
                    status = input.popupEvent(token, 1, 0);
                } catch (Throwable t) {
                    status = "error: " + t;
                }
                Log.i(TAG, "host popup token=" + token + " outside tap -> " + status);
            }
        });
        return layer;
    }

    private ViewGroup.MarginLayoutParams absoluteLayoutParams(Node node) {
        Prop b = node.prop(PROP_BOUNDS);
        if (b != null) {
            int w = b.rect[2] - b.rect[0];
            int h = b.rect[3] - b.rect[1];
            if (w > 0 && h > 0) {
                ViewGroup.MarginLayoutParams lp = new ViewGroup.MarginLayoutParams(w, h);
                lp.leftMargin = b.rect[0];
                lp.topMargin = b.rect[1];
                return lp;
            }
        }
        return new ViewGroup.MarginLayoutParams(ViewGroup.LayoutParams.MATCH_PARENT,
                ViewGroup.LayoutParams.MATCH_PARENT);
    }

    /** 窗口根（无父节点）的增量出现：把当前根移入 wrapper 并返回。 */
    private UiBridgeHostLayouts.Frame ensureOverlayWrapper() {
        if (overlayWrapper != null) return overlayWrapper;
        UiBridgeHostLayouts.Frame wrapper = newFrameLayout(context);
        if (root != null) {
            if (root.getParent() instanceof ViewGroup) {
                ((ViewGroup) root.getParent()).removeView(root);
            }
            // 旧根曾按 540x960 逻辑窗口由 MainActivity 缩放铺满内容区；移入
            // overlay wrapper 后 wrapper 自身才是缩放面，旧根必须回到未缩放态，
            // 否则宿主缩放与旧根缩放叠加（弹 Dialog 后整屏放大 ~1.44x 的根因）。
            root.setScaleX(1f);
            root.setScaleY(1f);
            root.setTranslationX(0f);
            root.setTranslationY(0f);
            wrapper.addView(root, new ViewGroup.MarginLayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
        }
        overlayWrapper = wrapper;
        root = wrapper;
        return wrapper;
    }

    private View materializeLeaf(Node node) {
        View v = UiBridgeViewFactory.create(context, node,
                new UiBridgeViewFactory.LayoutProvider() {
                    @Override
                    public View linear() {
                        return new UiBridgeHostLayouts.Linear(
                                context, absoluteViews, childGravity, childWeight);
                    }

                    @Override
                    public View frame() {
                        return newFrameLayout(context);
                    }

                    @Override
                    public View table() {
                        return new UiBridgeHostLayouts.Table(
                                context, absoluteViews, childGravity);
                    }

                    @Override
                    public View tableRow() {
                        return new UiBridgeHostLayouts.Row(
                                context, absoluteViews, childGravity);
                    }

                    @Override
                    public View relative() {
                        return new UiBridgeHostLayouts.Relative(
                                context, absoluteViews, childGravity);
                    }
                },
                dpToPx(4), dpToPx(8));
        applyProps(v, node);
        wireClick(v, node);
        return v;
    }

    private void attach(View parent, View child, Node node, Node parentNode) {
        if (!(parent instanceof ViewGroup)) {
            Log.w(TAG, "attach skipped: parent not a group (" + node.className + ")");
            return;
        }
        ViewGroup group = (ViewGroup) parent;
        if (node.guestViewId > 0) child.setId(node.guestViewId);
        if (group instanceof HostSpinner) {
            // Spinner is populated from its adapter projection; the guest selected
            // row is semantic detail rather than a second child of the dropdown.
            return;
        }
        if (group instanceof HostStackView) {
            return;
        }
        if (group instanceof HostRadioGroup) {
            child.setId(node.guestViewId);
        }
        if (group instanceof GuestChildContainer) {
            ((GuestChildContainer) group).addGuestChild(node.objectId, child);
            return;
        }
        // DrawerLayout：内容子项 match_parent，抽屉子项按 guest 窄宽 + 左缘
        // gravity；开合状态由宿主真 DrawerLayout 承担（guest 手势面不重放）。
        if (group instanceof androidx.drawerlayout.widget.DrawerLayout) {
            attachDrawerChild((androidx.drawerlayout.widget.DrawerLayout) group, child, node,
                    parentNode);
            return;
        }
        // 滚动容器：ScrollView 只接受单子项且忽略绝对 margin 摆放——内容子项
        // 按滚动内容自量（高度 WRAP_CONTENT），滚动由宿主真 ScrollView 承担。
        if (group instanceof ScrollView || group instanceof HorizontalScrollView) {
            if (group.getChildCount() > 0 && group.getChildAt(0) != child) {
                group.removeAllViews();
            }
            Prop childBounds = node.prop(PROP_BOUNDS);
            int contentWidth = childBounds == null ? 0
                    : childBounds.rect[2] - childBounds.rect[0];
            int contentHeight = childBounds == null ? 0
                    : childBounds.rect[3] - childBounds.rect[1];
            Prop measured = node.prop(PROP_MEASURED);
            if (contentWidth <= 0 && measured != null) contentWidth = measured.rect[0];
            if (contentHeight <= 0 && measured != null) contentHeight = measured.rect[1];
            Prop layoutParams = node.prop(PROP_LAYOUT_PARAMS);
            if (contentWidth <= 0 && layoutParams != null && layoutParams.rect[0] > 0) {
                contentWidth = layoutParams.rect[0];
            }
            if (contentHeight <= 0 && layoutParams != null && layoutParams.rect[1] > 0) {
                contentHeight = layoutParams.rect[1];
            }
            group.addView(child, group instanceof HorizontalScrollView
                    ? new HorizontalScrollView.LayoutParams(
                            contentWidth > 0
                                    ? contentWidth : ViewGroup.LayoutParams.WRAP_CONTENT,
                            ViewGroup.LayoutParams.MATCH_PARENT)
                    : new ScrollView.LayoutParams(
                            ViewGroup.LayoutParams.MATCH_PARENT,
                            contentHeight > 0
                                    ? contentHeight : ViewGroup.LayoutParams.WRAP_CONTENT));
            return;
        }
        Prop bounds = node.prop(PROP_BOUNDS);
        int w = 0;
        int h = 0;
        int left = 0;
        int top = 0;
        if (bounds != null) {
            left = bounds.rect[0];
            top = bounds.rect[1];
            w = bounds.rect[2] - bounds.rect[0];
            h = bounds.rect[3] - bounds.rect[1];
        }
        boolean absolute = w > 0 && h > 0;
        // Switch 的 thumb/track 和文本来源字体在当前宿主主题下自量最准确；
        // 固定 guest 估算宽度会把 “Switch enabled” 二次换行。
        if (child instanceof HostRadioGroup || child instanceof Switch
                || child instanceof ToggleButton
                || child instanceof CheckedTextView || child instanceof SeekBar
                || child instanceof RatingBar) {
            absolute = false;
        }
        // A LinearLayout child with unresolved guest bounds (notably Switch during
        // first-frame traversal) must not be overlapped by the next sibling's
        // stale absolute y. Keep the remaining siblings in flow order.
        if (absolute && group instanceof UiBridgeHostLayouts.Linear
                && group.getChildCount() > 0
                && !absoluteViews.containsKey(group.getChildAt(group.getChildCount() - 1))) {
            absolute = false;
        }
        // 文本节点被 guest 压成 <8px 高（自定义 Tab/搜索栏的中间态）时，绝对
        // 几何会把文字裁成一条线；改交宿主按文本自量（wrap_content）。
        if (absolute && h < 8 && child instanceof TextView) absolute = false;
        if (absolute && group instanceof HostGridLayout) absolute = false;
        Prop childLayout = node.prop(PROP_LAYOUT_PARAMS);
        if (absolute && child instanceof TextView
                && group instanceof UiBridgeHostLayouts.Linear
                && childLayout != null
                && childLayout.rect[1] == ViewGroup.LayoutParams.WRAP_CONTENT) {
            // LinearLayout's semantic placement is flow. Using stale guest
            // top coordinates after the host font wraps to another line makes
            // adjacent status rows overlap.
            absolute = false;
        }
        // RadioGroup 的 guest 行高贴近文本框，宿主 RadioButton 有最小触控尺寸；
        // 固定 guest 高度会裁掉第三项，交由 LinearLayout 按真实子项自量。
        if (absolute && child instanceof HostRadioGroup) absolute = false;
        ViewGroup.MarginLayoutParams lp;
        if (absolute) {
            // guest bounds 为父容器相对坐标（AOSP View.mLeft/mTop 口径）：
            // 直接作为宿主的 left/top margin，不再减父原点。
            int hostHeight = h;
            Prop guestLayout = node.prop(PROP_LAYOUT_PARAMS);
            if (child instanceof TextView && guestLayout != null
                    && guestLayout.rect[1] == ViewGroup.LayoutParams.WRAP_CONTENT) {
                hostHeight = estimatedTextViewHeight((TextView) child, w, h);
            }
            hostHeight = Math.max(hostHeight, child.getMinimumHeight());
            child.setMinimumHeight(hostHeight);
            lp = new ViewGroup.MarginLayoutParams(w, hostHeight);
            lp.leftMargin = left;
            lp.topMargin = top;
            absoluteViews.put(child, Boolean.TRUE);
        } else {
            // traversal 未收敛（节点几何为空）：布局归宿主。按 guest
            // LayoutParams 的宽高意图（MATCH_PARENT / WRAP_CONTENT / 定值）
            // 交宿主真 View 自行 measure；位置由宿主容器顺序摆放。
            Prop glp = node.prop(PROP_LAYOUT_PARAMS);
            Prop measured = node.prop(PROP_MEASURED);
            Prop margins = node.prop(PROP_LAYOUT_MARGINS);
            int gw = glp != null ? glp.rect[0] : 0;
            int gh = glp != null ? glp.rect[1] : 0;
            int mw = measured != null ? measured.rect[0] : 0;
            int mh = measured != null ? measured.rect[1] : 0;
            Prop weight = node.prop(PROP_LAYOUT_WEIGHT);
            float wv = weight != null ? weight.f : 0f;
            boolean weightedLinear = wv > 0
                    && parent instanceof UiBridgeHostLayouts.Linear;
            if (weightedLinear) childWeight.put(child, wv);
            else childWeight.remove(child);
            // 0dp + weight 是"剩余空间分配"占位（AOSP LinearLayout）：尺寸 0
            // 保留到宿主 measure 的权重轮再展开，不能当 WRAP_CONTENT。
            int lw = weightedLinear && gw == 0 ? 0 : lpDimension(gw, mw);
            int lh = weightedLinear && gh == 0 ? 0 : lpDimension(gh, mh);
            if (!(group instanceof HostGridLayout)
                    && child instanceof TextView
                    && gh == ViewGroup.LayoutParams.WRAP_CONTENT) {
                int availableWidth = lw > 0 ? lw : (w > 0 ? w : mw);
                int estimated = estimatedTextViewHeight((TextView) child,
                        availableWidth, h);
                child.setMinimumHeight(estimated);
            }
            if (child instanceof ProgressBar
                    && gh == ViewGroup.LayoutParams.WRAP_CONTENT && mh > 0) {
                lh = mh;
            }
            if (child instanceof RatingBar) {
                lw = 480;
                lh = 114;
            }
            if (child instanceof ToggleButton) {
                lw = ViewGroup.LayoutParams.MATCH_PARENT;
                lh = 96;
            }
            if (child instanceof CheckedTextView) {
                lw = ViewGroup.LayoutParams.MATCH_PARENT;
                lh = 70;
            }
            if (child instanceof SeekBar) {
                lw = ViewGroup.LayoutParams.MATCH_PARENT;
                lh = 36;
            }
            if (child instanceof HostSpinner) {
                lw = ViewGroup.LayoutParams.MATCH_PARENT;
                lh = 48;
            }
            if (child instanceof HostRadioGroup) {
                lw = lpDimension(gw, mw);
                lh = ViewGroup.LayoutParams.WRAP_CONTENT;
            }
            lp = new ViewGroup.MarginLayoutParams(lw, lh);
            if (margins != null) {
                // ViewGroup.MarginLayoutParams keeps signed margins. Negative
                // margins are valid Android geometry and intentionally make a
                // child larger than its parent (canvas glow margins use this
                // Android layout behavior), so clamping changes semantics.
                lp.leftMargin = margins.rect[0];
                lp.topMargin = margins.rect[1];
                lp.rightMargin = margins.rect[2];
                lp.bottomMargin = margins.rect[3];
            }
            if (child instanceof ToggleButton) {
                lp.topMargin = Math.max(lp.topMargin, 16);
            }
            Prop grav = node.prop(PROP_LAYOUT_GRAVITY);
            if (grav != null) childGravity.put(child, grav.asInt());
            absoluteViews.remove(child);
        }
        if (group instanceof HostGridLayout && child instanceof TextView) {
            Prop guestGravity = node.prop(PROP_GRAVITY);
            if (guestGravity != null && guestGravity.asInt() != 0) {
                TextView text = (TextView) child;
                text.setGravity(guestGravity.asInt());
                if ((guestGravity.asInt() & Gravity.HORIZONTAL_GRAVITY_MASK)
                        == Gravity.CENTER_HORIZONTAL) {
                    text.setTextAlignment(View.TEXT_ALIGNMENT_CENTER);
                }
            }
        }
        group.addView(child, lp);
    }

    private static int estimatedTextViewHeight(TextView text, int width, int fallback) {
        CharSequence value = text.getText();
        int available = Math.max(1, width - text.getPaddingLeft()
                - text.getPaddingRight());
        int lines = Math.max(1, (int) Math.ceil(
                text.getPaint().measureText(value == null ? "" : value.toString())
                        / (float) available));
        return Math.max(fallback, lines * text.getLineHeight()
                + text.getPaddingTop() + text.getPaddingBottom());
    }

    // ---- DrawerLayout（guest androidx 垫片 -> 宿主真 DrawerLayout）----

    /**
     * 抽屉子项挂接：第一个/宽 match_parent 的子项是内容面（MATCH_PARENT 铺满），
     * 定宽或 start/end gravity 的子项是抽屉面（窄宽 + Start gravity）。
     * guest 的 layout_gravity 字符串属性在 VM inflater 侧不解析成位值，因此
     * 以"具名宽度"为主判据（本 app 抽屉固定 200dp）。
     */
    private void attachDrawerChild(final androidx.drawerlayout.widget.DrawerLayout group,
                                   View child, Node node, Node parentNode) {
        Prop glp = node.prop(PROP_LAYOUT_PARAMS);
        int gw = glp != null ? glp.rect[0] : 0;
        int gh = glp != null ? glp.rect[1] : 0;
        Prop grav = node.prop(PROP_LAYOUT_GRAVITY);
        int g = grav != null ? grav.asInt() : 0;
        boolean gravityDrawer =
                (g & Gravity.HORIZONTAL_GRAVITY_MASK)
                        == (GravityCompat.START & Gravity.HORIZONTAL_GRAVITY_MASK)
                        || (g & Gravity.HORIZONTAL_GRAVITY_MASK)
                        == (GravityCompat.END & Gravity.HORIZONTAL_GRAVITY_MASK);
        boolean drawer = gravityDrawer || gw > 0;
        if (!drawer) {
            // 内容面：与宿主 DrawerLayout 同尺寸，绝对子项照旧由 Host 容器自摆。
            group.addView(child, new androidx.drawerlayout.widget.DrawerLayout.LayoutParams(
                    ViewGroup.LayoutParams.MATCH_PARENT,
                    ViewGroup.LayoutParams.MATCH_PARENT));
        } else {
            int width = gw > 0 ? gw : dpToPx(200);
            if (gw <= 0) {
                Prop b = node.prop(PROP_BOUNDS);
                int bw = b != null ? b.rect[2] - b.rect[0] : 0;
                if (bw > 0) width = bw;
            }
            int height = gh > 0 ? gh : ViewGroup.LayoutParams.MATCH_PARENT;
            group.addView(child, new androidx.drawerlayout.widget.DrawerLayout.LayoutParams(
                    width, height, GravityCompat.START));
        }
        absoluteViews.remove(child);
        // 首帧重建时 kPropDrawerOpen 先于子项落地（applyProps 在叶创建时执行）：
        // 抽屉子项挂上后按父节点状态校准宿主开合。
        Prop open = parentNode != null ? parentNode.prop(PROP_DRAWER_OPEN) : null;
        applyDrawerState(group, open != null && open.asInt() != 0);
    }

    private int dpToPx(int dp) {
        return Math.round(dp * context.getResources().getDisplayMetrics().density);
    }

    private UiBridgeHostLayouts.Frame newFrameLayout(Context context) {
        return new UiBridgeHostLayouts.Frame(context, absoluteViews, childGravity);
    }

    /** 宿主 DrawerLayout 是否已有 START gravity 的抽屉子项（无子项时开合会抛）。 */
    private static boolean hasDrawerChild(androidx.drawerlayout.widget.DrawerLayout group) {
        for (int i = 0; i < group.getChildCount(); i++) {
            ViewGroup.LayoutParams p = group.getChildAt(i).getLayoutParams();
            // START=0x00800003；先按水平掩码取绝对缘（LTR 下等于 LEFT=3）。
            if (p instanceof androidx.drawerlayout.widget.DrawerLayout.LayoutParams
                    && (((androidx.drawerlayout.widget.DrawerLayout.LayoutParams) p).gravity
                            & Gravity.HORIZONTAL_GRAVITY_MASK)
                            == (GravityCompat.START & Gravity.HORIZONTAL_GRAVITY_MASK)) {
                return true;
            }
        }
        return false;
    }

    /** 按 guest 状态开合宿主原生抽屉；快照回写期间抑制手势回灌回声。 */
    private void applyDrawerState(final androidx.drawerlayout.widget.DrawerLayout group,
                                  boolean open) {
        if (!hasDrawerChild(group)) return;
        applyDrawerAccessibility(group, open);
        if (group.isDrawerOpen(GravityCompat.START) == open) return;
        suppressDrawerEvents.add(group);
        try {
            if (open) group.openDrawer(GravityCompat.START);
            else group.closeDrawer(GravityCompat.START);
            drawerLastApplied.put(group, open);  // 动画结束的回声在 dispatchDrawer 丢弃
        } catch (Throwable t) {
            Log.w(TAG, "drawer state apply failed open=" + open, t);
        } finally {
            suppressDrawerEvents.remove(group);
        }
    }

    private static void applyDrawerAccessibility(
            androidx.drawerlayout.widget.DrawerLayout group, boolean open) {
        for (int i = 0; i < group.getChildCount(); i++) {
            View child = group.getChildAt(i);
            ViewGroup.LayoutParams params = child.getLayoutParams();
            boolean drawer = params instanceof androidx.drawerlayout.widget.DrawerLayout.LayoutParams
                    && ((((androidx.drawerlayout.widget.DrawerLayout.LayoutParams) params).gravity
                            & Gravity.HORIZONTAL_GRAVITY_MASK)
                            == (GravityCompat.START & Gravity.HORIZONTAL_GRAVITY_MASK));
            if (drawer) {
                child.setImportantForAccessibility(open
                        ? View.IMPORTANT_FOR_ACCESSIBILITY_AUTO
                        : View.IMPORTANT_FOR_ACCESSIBILITY_NO_HIDE_DESCENDANTS);
            }
        }
    }

    // ---- Toolbar / AutoCompleteTextView / DatePicker / TimePicker ----

    /** 原生 app bar 重建：标题/子标题/汉堡导航按钮/溢出菜单。 */
    private void applyToolbarProps(final android.widget.Toolbar tb, Node node) {
        Prop title = node.prop(PROP_TEXT);
        if (title != null && title.s != null) {
            tb.setTitle(title.s);
        }
        Prop subtitle = node.prop(PROP_SUBTITLE);
        if (subtitle != null && subtitle.s != null) {
            tb.setSubtitle(subtitle.s);
        }
        Prop nav = node.prop(PROP_NAV_CLICK);
        Prop navIcon = node.prop(PROP_NAV_ICON);
        boolean navWanted = nav != null && nav.asInt() != 0
                && navIcon != null && navIcon.asInt() != 0;
        if (navWanted) {
            if (toolbarNavInstalled.add(tb)) {
                tb.setNavigationIcon(context.getDrawable(R.drawable.runtime_hamburger));
                tb.setNavigationOnClickListener(vv -> {
                    String status;
                    try {
                        status = input.click(node.objectId);
                    } catch (Throwable t) {
                        status = "error: " + t;
                    }
                    Log.i(TAG, "host toolbar nav objectId=" + node.objectId + " -> " + status);
                });
            }
        } else if (toolbarNavInstalled.remove(tb)) {
            tb.setNavigationIcon(null);
        }
        final int objectId = node.objectId;
        if (toolbarMenuListenersInstalled.add(tb)) {
            tb.setOnMenuItemClickListener(item -> {
                String status;
                try {
                    status = input.menuClick(objectId,
                            item.getItemId());
                } catch (Throwable t) {
                    status = "error: " + t;
                }
                Log.i(TAG, "host toolbar menu objectId=" + objectId + " index="
                        + item.getItemId() + " -> " + status);
                return true;
            });
        }
        Prop menuProp = node.prop(PROP_MENU_ITEMS);
        String joined = menuProp != null && menuProp.s != null ? menuProp.s : "";
        String prev = appliedToolbarMenu.get(tb);
        if (!joined.equals(prev)) {
            appliedToolbarMenu.put(tb, joined);
            Menu hostMenu = tb.getMenu();
            hostMenu.clear();
            if (!joined.isEmpty()) {
                String[] items = joined.split("\n");
                for (int i = 0; i < items.length; i++) {
                    hostMenu.add(0, i, i, items[i]);
                }
            }
            Log.i(TAG, "toolbar menu rebuilt items=" + (joined.isEmpty() ? 0
                    : joined.split("\n").length));
        }
    }

    /** AutoCompleteTextView：建议项镜像 -> 宿主真控件下拉适配器。 */
    private void applySuggestions(AutoCompleteTextView actv, Node node) {
        Prop sugg = node.prop(PROP_SUGGESTIONS);
        String joined = sugg != null && sugg.s != null ? sugg.s : "";
        String prev = appliedSuggestions.get(actv);
        if (joined.equals(prev)) return;
        appliedSuggestions.put(actv, joined);
        String[] items = joined.isEmpty() ? new String[0] : joined.split("\n");
        actv.setAdapter(new ArrayAdapter<>(context,
                android.R.layout.simple_dropdown_item_1line, items));
        actv.setThreshold(1);
    }

    /** DatePicker：宿主日历改动回灌 guest（快照回写触发的回调抑制）。 */
    private void applyDateProps(final DatePicker dp, Node node) {
        final int objectId = node.objectId;
        if (dateListenersInstalled.add(dp)) {
            dp.setOnDateChangedListener((view, year, monthOfYear, dayOfMonth) -> {
                if (suppressDateEvents.contains(dp)) return;
                dispatchFields(objectId, year, monthOfYear, dayOfMonth);
            });
        }
        Prop date = node.prop(PROP_DATE);
        if (date != null && date.rect[0] > 1) {
            suppressDateEvents.add(dp);
            try {
                dp.updateDate(date.rect[0], date.rect[1], date.rect[2]);
            } catch (Throwable t) {
                Log.w(TAG, "date apply failed", t);
            } finally {
                suppressDateEvents.remove(dp);
            }
        }
    }

    /** TimePicker：宿主时钟/输入改动回灌 guest。 */
    private void applyTimeProps(final TimePicker tp, Node node) {
        final int objectId = node.objectId;
        if (timeListenersInstalled.add(tp)) {
            tp.setOnTimeChangedListener((view, hourOfDay, minute) -> {
                if (suppressTimeEvents.contains(tp)) return;
                dispatchFields(objectId, hourOfDay, minute, 0);
            });
        }
        Prop time = node.prop(PROP_TIME);
        if (time != null && time.rect[0] >= 0 && time.rect[0] <= 23 && time.rect[1] >= 0
                && time.rect[1] <= 59) {
            suppressTimeEvents.add(tp);
            try {
                tp.setHour(time.rect[0]);
                tp.setMinute(time.rect[1]);
            } catch (Throwable t) {
                Log.w(TAG, "time apply failed", t);
            } finally {
                suppressTimeEvents.remove(tp);
            }
        }
    }

    private void dispatchFields(int objectId, int a, int b, int c) {
        String status;
        try {
            status = input.fields(objectId, a, b, c);
        } catch (Throwable t) {
            status = "error: " + t;
        }
        Log.i(TAG, "host fields objectId=" + objectId + " " + a + "," + b + "," + c
                + " -> " + status);
    }

    /** guest LayoutParams 宽高 -> 宿主布局约束。
     *  WRAP_CONTENT 有已测尺寸时优先用已测值（traversal 中断前的有效测量），
     *  否则交宿主按内容自量。 */
    private static int lpDimension(int v, int measured) {
        // measured 不作为 fallback 尺寸：traversal 中断前的测量可能带着极端
        // 约束值（实测 TextView mMeasuredWidth=49152），宿主直接采用会撑爆
        // 布局。WRAP_CONTENT 交宿主按内容自量最稳。
        if (v > 0) return v;
        if (v == ViewGroup.LayoutParams.MATCH_PARENT) {
            return ViewGroup.LayoutParams.MATCH_PARENT;
        }
        return ViewGroup.LayoutParams.WRAP_CONTENT;
    }

    private void applyProps(View v, Node node) {
        applyTextProps(v, node);
        applyImageProps(v, node);
        applyBackgroundProps(v, node);
        applyControlProps(v, node);
        applySelectionProps(v, node);
        applyWidgetProps(v, node);
        applyLayoutProps(v, node);
    }

    private void applyTextProps(View v, Node node) {
        if (v instanceof TextView) {
            TextView tv = (TextView) v;
            Prop text = node.prop(PROP_TEXT);
            if (text != null && text.s != null) {
                // 文本未变不重设：AutoCompleteTextView 收到程序化 setText 会
                // dismiss 下拉弹层（打字 → 回灌 → 快照回写把弹层秒关的根因）。
                CharSequence current = tv.getText();
                String cur = current != null ? current.toString() : "";
                if (text.s.equals(cur)) {
                    pendingHostEdits.remove(tv);  // guest 已追平宿主输入
                } else {
                    Long pendingAt = pendingHostEdits.get(tv);
                    boolean hostEditing = pendingAt != null
                            && android.os.SystemClock.uptimeMillis() - pendingAt < 1500;
                    if (!hostEditing) {
                        // 快照回写文本：抑制 TextWatcher，避免 host->guest 回声
                        // （用户键入仍正常回灌）。
                        pendingHostEdits.remove(tv);
                        suppressTextEvents.add(tv);
                        tv.setText(text.s);
                        suppressTextEvents.remove(tv);
                    }
                }
            }
            Prop ts = node.prop(PROP_TEXT_SIZE);
            if (ts != null && ts.f > 0 && Math.abs(tv.getTextSize() - ts.f) > 0.5f) {
                tv.setTextSize(TypedValue.COMPLEX_UNIT_PX, ts.f);
            }
            // 0 = guest 未显式设色（AOSP 落主题色）；不要用 0 覆盖宿主默认，
            // 否则文字透明不可见。
            Prop tc = node.prop(PROP_TEXT_COLOR);
            if (tc != null && tc.asInt() != 0) tv.setTextColor(tc.asInt());
            else if ("TextView".equals(node.className)
                    || "android.widget.TextView".equals(node.className)) {
                boolean night = (context.getResources().getConfiguration().uiMode
                        & Configuration.UI_MODE_NIGHT_MASK)
                        == Configuration.UI_MODE_NIGHT_YES;
                tv.setTextColor(night ? 0xB3FFFFFF : 0x8A000000);
            }
            Prop textStyle = node.prop(PROP_TEXT_STYLE);
            Prop fontFamily = node.prop(PROP_FONT_FAMILY);
            if ((textStyle != null && textStyle.asInt() != 0)
                    || (fontFamily != null && fontFamily.s != null
                            && !fontFamily.s.isEmpty())) {
                Typeface base = fontFamily != null && "monospace".equalsIgnoreCase(fontFamily.s)
                        ? Typeface.MONOSPACE : Typeface.DEFAULT;
                int style = textStyle != null ? textStyle.asInt() : Typeface.NORMAL;
                tv.setTypeface(base, style);
            }
            Prop includePadding = node.prop(PROP_INCLUDE_FONT_PADDING);
            if (includePadding != null) {
                tv.setIncludeFontPadding(includePadding.asInt() != 0);
            }
            Prop lineSpacing = node.prop(PROP_LINE_SPACING);
            if (lineSpacing != null && lineSpacing.bytes != null
                    && lineSpacing.bytes.length >= 8) {
                ByteBuffer spacing = ByteBuffer.wrap(lineSpacing.bytes)
                        .order(ByteOrder.LITTLE_ENDIAN);
                tv.setLineSpacing(spacing.getFloat(), spacing.getFloat());
            }
            Prop letterSpacing = node.prop(PROP_LETTER_SPACING);
            if (letterSpacing != null) tv.setLetterSpacing(letterSpacing.f);
            Prop gv = node.prop(PROP_GRAVITY);
            if (gv != null && gv.asInt() != 0) tv.setGravity(gv.asInt());
            Prop spans = node.prop(PROP_TEXT_SPANS);
            if (spans != null && spans.bytes != null && text != null && text.s != null) {
                SpannableString styled = new SpannableString(text.s);
                ByteBuffer in = ByteBuffer.wrap(spans.bytes).order(ByteOrder.LITTLE_ENDIAN);
                if (in.remaining() >= 4) {
                    in.getInt(); // guest count; parse by payload length for forward tolerance
                    while (in.remaining() >= 16) {
                        int type = in.getInt();
                        int start = Math.max(0, Math.min(in.getInt(), styled.length()));
                        int end = Math.max(start, Math.min(in.getInt(), styled.length()));
                        int value = in.getInt();
                        Object span = null;
                        if (type == 1) span = new ForegroundColorSpan(value);
                        else if (type == 2) span = new BackgroundColorSpan(value);
                        else if (type == 3) span = new StyleSpan(value);
                        else if (type == 4) span = new RelativeSizeSpan(value / 1000f);
                        else if (type == 5) span = new StrikethroughSpan();
                        else if (type == 6 && value != 0) span = new TypefaceSpan("monospace");
                        if (span != null && end > start) {
                            styled.setSpan(span, start, end, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
                        }
                    }
                }
                tv.setText(styled);
            }
        }
    }

    private void applyImageProps(View v, Node node) {
        if (v instanceof ImageView) {
            Prop pixels = node.prop(PROP_IMAGE_PIXELS);
            Prop img = node.prop(PROP_IMAGE_BYTES);
            Drawable imageDrawable = HostRoundedDrawable.unwrap(((ImageView) v).getDrawable());
            Bitmap bmp = null;
            if (pixels != null && pixels.bytes != null) {
                bmp = decodeGuestPixels(pixels.bytes);
            } else if (img != null && img.bytes != null && img.bytes.length > 0) {
                bmp = BitmapFactory.decodeByteArray(img.bytes, 0, img.bytes.length);
            }
            if (bmp != null) {
                imageDrawable = new BitmapDrawable(context.getResources(), bmp);
            } else {
                // XML vector / 非位图 drawable：按 guest resId 用 guest APK 的
                // 真实资源表装载宿主 Drawable（图标/层列表等通用出画）。
                Prop ir = node.prop(PROP_IMAGE_RESOURCE);
                int resId = ir != null ? ir.asInt() : 0;
                if (resId != 0 && drawableLoader != null) {
                    Drawable d = drawableLoader.load(resId);
                    if (d != null) imageDrawable = d;
                }
            }
            Prop scaleType = node.prop(PROP_IMAGE_SCALE_TYPE);
            ImageView.ScaleType[] scaleTypes = ImageView.ScaleType.values();
            int scaleOrdinal = scaleType != null
                    ? Math.max(0, Math.min(scaleType.asInt(), scaleTypes.length - 1)) : 3;
            ((ImageView) v).setScaleType(scaleTypes[scaleOrdinal]);
            Prop radii = node.prop(PROP_IMAGE_RADII);
            if (imageDrawable != null && radii != null && radii.bytes != null
                    && radii.bytes.length >= 32) {
                ByteBuffer values = ByteBuffer.wrap(radii.bytes).order(ByteOrder.LITTLE_ENDIAN);
                float[] decoded = new float[8];
                for (int i = 0; i < 8; i++) decoded[i] = values.getFloat();
                imageDrawable = new HostRoundedDrawable(imageDrawable, decoded);
            }
            ((ImageView) v).setImageDrawable(imageDrawable);
        }
    }

    private void applyBackgroundProps(View v, Node node) {
        Prop backgroundResource = node.prop(PROP_BACKGROUND_RESOURCE);
        int resourceId = backgroundResource != null ? backgroundResource.asInt() : 0;
        boolean resourceApplied = false;
        if (resourceId != 0 && drawableLoader != null) {
            Drawable drawable = drawableLoader.load(resourceId);
            if (drawable != null) {
                if (v.getBackground() != drawable) {
                    v.setBackground(drawable);
                }
                resourceApplied = true;
            }
        }
        Prop dynamicBackground = node.prop(PROP_BACKGROUND_DRAWABLE);
        if (dynamicBackground != null && dynamicBackground.bytes != null) {
            Drawable drawable = decodeGuestDrawable(dynamicBackground.bytes);
            if (drawable != null) {
                v.setBackground(drawable);
                if (drawable.isStateful()) {
                    drawable.setState(v.getDrawableState());
                }
                resourceApplied = true;
            }
        }
        Prop bg = node.prop(PROP_BG_COLOR);
        if (!resourceApplied && bg != null && bg.asInt() != 0) {
            // 0 = guest 未设背景（AOSP no background）：保留宿主控件默认背景。
            // 同色不重设：每帧 setBackgroundColor 会触发一次布局。
            Drawable currentBg = v.getBackground();
            int currentColor =
                    currentBg instanceof ColorDrawable ? ((ColorDrawable) currentBg).getColor() : 0;
            if (currentColor != bg.asInt()) {
                v.setBackgroundColor(bg.asInt());
            }
        }
        Prop backgroundTint = node.prop(PROP_BACKGROUND_TINT);
        if (backgroundTint != null && backgroundTint.asInt() != 0) {
            Integer applied = appliedBackgroundTint.get(v);
            int tint = backgroundTint.asInt();
            if (applied == null || applied != tint) {
                v.setBackgroundTintList(ColorStateList.valueOf(tint));
                appliedBackgroundTint.put(v, tint);
            }
        }
    }

    private void applyControlProps(View v, Node node) {
        if (v instanceof ProgressBar) {
            Prop progress = node.prop(PROP_PROGRESS);
            if (progress != null) ((ProgressBar) v).setProgress(progress.asInt());
            Prop accent = node.prop(PROP_ACCENT_COLOR);
            if (accent != null && accent.asInt() != 0) {
                ColorStateList tint = ColorStateList.valueOf(accent.asInt());
                ((ProgressBar) v).setProgressTintList(tint);
                ((ProgressBar) v).setIndeterminateTintList(tint);
            }
        }
        if (v instanceof CompoundButton) {
            // Switch/CheckBox/RadioButton/ToggleButton 选中态（guest mChecked）
            Prop checked = node.prop(PROP_CHECKED);
            if (checked != null) {
                ((CompoundButton) v).setChecked(checked.asInt() != 0);
            }
            Prop accent = node.prop(PROP_ACCENT_COLOR);
            if (accent != null && accent.asInt() != 0) {
                int color = accent.asInt();
                ColorStateList tint = ColorStateList.valueOf(color);
                CompoundButton button = (CompoundButton) v;
                if (button instanceof Switch) {
                    Switch toggle = (Switch) button;
                    toggle.setThumbTintList(tint);
                    toggle.setTrackTintList(ColorStateList.valueOf(
                            (color & 0x00FFFFFF) | (((color >>> 24) / 3) << 24)));
                } else {
                    button.setButtonTintList(tint);
                }
            }
        }
        if (v instanceof SeekBar) {
            Prop accent = node.prop(PROP_ACCENT_COLOR);
            if (accent != null && accent.asInt() != 0) {
                ColorStateList tint = ColorStateList.valueOf(accent.asInt());
                ((SeekBar) v).setThumbTintList(tint);
                ((SeekBar) v).setProgressTintList(tint);
            }
        }
    }

    private void applySelectionProps(View v, Node node) {
        if (v instanceof CheckedTextView) {
            Prop checked = node.prop(PROP_CHECKED);
            if (checked != null) {
                ((CheckedTextView) v).setChecked(checked.asInt() != 0);
            }
            // The gallery's CheckedTextView intentionally has no check-mark
            // drawable; native host defaults otherwise add an unrelated box.
            ((CheckedTextView) v).setCheckMarkDrawable(null);
        }
        if (v instanceof RatingBar) {
            RatingBar ratingBar = (RatingBar) v;
            Prop stars = node.prop(PROP_NUM_STARS);
            if (stars != null && stars.asInt() > 0) {
                ratingBar.setNumStars(stars.asInt());
            }
            Prop rating = node.prop(PROP_RATING);
            if (rating != null) {
                // 快照回写评分：抑制 fromUser 回灌（用户拖星仍正常）。
                suppressRatingEvents.add(ratingBar);
                ratingBar.setRating(rating.f);
                suppressRatingEvents.remove(ratingBar);
            }
        }
    }

    private void applyWidgetProps(View v, Node node) {
        if (v instanceof androidx.drawerlayout.widget.DrawerLayout) {
            Prop open = node.prop(PROP_DRAWER_OPEN);
            if (open != null) {
                applyDrawerState((androidx.drawerlayout.widget.DrawerLayout) v,
                        open.asInt() != 0);
            }
        }
        if (v instanceof android.widget.Toolbar) {
            applyToolbarProps((android.widget.Toolbar) v, node);
        }
        if (v instanceof android.widget.TextClock) {
            android.widget.TextClock clock = (android.widget.TextClock) v;
            Prop format12 = node.prop(PROP_TEXT_CLOCK_FORMAT_12);
            Prop format24 = node.prop(PROP_TEXT_CLOCK_FORMAT_24);
            Prop zone = node.prop(PROP_TEXT_CLOCK_TIME_ZONE);
            if (format12 != null && format12.s != null) {
                clock.setFormat12Hour(format12.s);
            }
            if (format24 != null && format24.s != null) {
                clock.setFormat24Hour(format24.s);
            }
            if (zone != null && zone.s != null && !zone.s.isEmpty()) {
                clock.setTimeZone(zone.s);
            }
        }
        if (v instanceof AutoCompleteTextView) {
            applySuggestions((AutoCompleteTextView) v, node);
        }
        if (v instanceof DatePicker) {
            applyDateProps((DatePicker) v, node);
        }
        if (v instanceof TimePicker) {
            applyTimeProps((TimePicker) v, node);
        }
        if (v instanceof VideoView) {
            applyVideoProps((VideoView) v, node);
        }
        if (v instanceof SearchView) {
            SearchView search = (SearchView) v;
            search.setIconifiedByDefault(false);
            search.setQueryHint("Search widgets");
            Prop text = node.prop(PROP_TEXT);
            if (text != null && text.s != null
                    && !text.s.contentEquals(search.getQuery())) {
                search.setQuery(text.s, false);
            }
        }
        if (v instanceof NumberPicker) {
            NumberPicker picker = (NumberPicker) v;
            picker.setMinValue(1);
            picker.setMaxValue(9);
            picker.setWrapSelectorWheel(false);
            Prop text = node.prop(PROP_TEXT);
            if (text != null && text.s != null) {
                try {
                    picker.setValue(Integer.parseInt(text.s.trim()));
                } catch (NumberFormatException ignored) {
                }
            }
        }
        if (v instanceof CalendarView) {
            Prop date = node.prop(PROP_DATE);
            if (date != null) {
                java.util.Calendar value = java.util.Calendar.getInstance();
                value.clear();
                value.set(date.rect[0], Math.max(0, date.rect[1] - 1), date.rect[2]);
                ((CalendarView) v).setDate(value.getTimeInMillis());
            }
        }
        if (v instanceof WebView) {
            Prop text = node.prop(PROP_TEXT);
            String html = text != null && text.s != null ? text.s : "";
            String previous = appliedWebContent.get(v);
            if (!html.equals(previous)) {
                ((WebView) v).setBackgroundColor(0xFFFFFFFF);
                ((WebView) v).loadDataWithBaseURL(null, html, "text/html", "UTF-8", null);
                appliedWebContent.put(v, html);
            }
        }
        if (v instanceof HostViewPager2) {
            Prop pagerItem = node.prop(PROP_PAGER_ITEM);
            if (pagerItem != null) {
                ((HostViewPager2) v).applyCurrentItem(pagerItem.asInt());
            }
        }
        if (v instanceof HostRadioGroup) {
            Prop checkedId = node.prop(PROP_RADIO_CHECKED_ID);
            if (checkedId != null) {
                ((HostRadioGroup) v).applyCheckedId(checkedId.asInt());
            }
        }
        if (v instanceof HostGridView) {
            Prop columns = node.prop(PROP_GRID_COLUMNS);
            if (columns != null) ((HostGridView) v).applyColumns(columns.asInt());
        }
        if (v instanceof HostSpinner) {
            HostSpinner spinner = (HostSpinner) v;
            Prop items = node.prop(PROP_ADAPTER_ITEMS);
            Prop selection = node.prop(PROP_ADAPTER_SELECTION);
            spinner.applyItems(items != null ? items.s : "",
                    selection != null ? selection.asInt() : 0);
            spinner.setGuestSelectionListener(
                    position -> dispatchAdapterSelection(node.objectId, position));
        }
        if (v instanceof HostStackView) {
            Prop items = node.prop(PROP_ADAPTER_ITEMS);
            Prop selection = node.prop(PROP_ADAPTER_SELECTION);
            ((HostStackView) v).applyItems(items != null ? items.s : "",
                    selection != null ? selection.asInt() : 0);
        }
        if (v instanceof UiBridgeHostLayouts.Linear) {
            Prop g = node.prop(PROP_GRAVITY);
            if (g != null) ((UiBridgeHostLayouts.Linear) v).gravityProp = g.asInt();
            Prop o = node.prop(PROP_ORIENTATION);
            if (o != null) ((UiBridgeHostLayouts.Linear) v).orientationProp = o.asInt();
        }
        if (v instanceof android.widget.GridLayout) {
            Prop o = node.prop(PROP_ORIENTATION);
            if (o != null) {
                ((android.widget.GridLayout) v).setOrientation(
                        o.asInt() == android.widget.GridLayout.HORIZONTAL
                                ? android.widget.GridLayout.HORIZONTAL
                                : android.widget.GridLayout.VERTICAL);
            }
            Prop columns = node.prop(PROP_GRID_COLUMNS);
            if (columns != null && v instanceof HostGridLayout) {
                ((HostGridLayout) v).applyColumnCount(columns.asInt());
            }
        }
    }

    private void applyLayoutProps(View v, Node node) {
        Prop pad = node.prop(PROP_PADDING);
        if (pad != null
                && (v.getPaddingLeft() != pad.rect[0] || v.getPaddingTop() != pad.rect[1]
                        || v.getPaddingRight() != pad.rect[2]
                        || v.getPaddingBottom() != pad.rect[3])) {
            v.setPadding(pad.rect[0], pad.rect[1], pad.rect[2], pad.rect[3]);
        }
        applyGuestCanvasDraw(v, node);
        Prop vis = node.prop(PROP_VISIBILITY);
        if (vis != null) v.setVisibility(vis.asInt());
        if (v instanceof android.widget.TextSwitcher
                || v instanceof android.widget.ImageSwitcher
                || v instanceof android.widget.ViewFlipper) {
            Prop displayedChild = node.prop(PROP_DISPLAYED_CHILD);
            if (displayedChild != null) {
                ((android.widget.ViewAnimator) v).setDisplayedChild(
                        displayedChild.asInt());
            }
        }
        Prop scroll = node.prop(PROP_SCROLL);
        if (scroll != null
                && (v.getScrollX() != scroll.rect[0] || v.getScrollY() != scroll.rect[1])) {
            final int targetScrollX = scroll.rect[0];
            final int targetScrollY = scroll.rect[1];
            v.scrollTo(targetScrollX, targetScrollY);
            // ScrollView clamps scrollTo() while its content child is not attached
            // yet. Reapply after the current materialization pass has measured it.
            v.post(() -> {
                boolean relayout = false;
                if (v instanceof ViewGroup) {
                    ViewGroup scrollGroup = (ViewGroup) v;
                    if (scrollGroup.getChildCount() > 0) {
                        View content = scrollGroup.getChildAt(0);
                        ViewGroup.LayoutParams params = content.getLayoutParams();
                        if (params != null && targetScrollY > 0
                                && content.getHeight() < targetScrollY + v.getHeight()) {
                            int requiredHeight = targetScrollY + v.getHeight();
                            params.height = requiredHeight;
                            content.setLayoutParams(params);
                            content.setMinimumHeight(requiredHeight);
                            relayout = true;
                        }
                        if (params != null && targetScrollX > 0
                                && content.getWidth() < targetScrollX + v.getWidth()) {
                            int requiredWidth = targetScrollX + v.getWidth();
                            params.width = requiredWidth;
                            content.setLayoutParams(params);
                            content.setMinimumWidth(requiredWidth);
                            relayout = true;
                        }
                    }
                }
                if (relayout) {
                    v.requestLayout();
                    v.post(() -> v.scrollTo(targetScrollX, targetScrollY));
                    return;
                }
                if (v.getScrollX() != targetScrollX || v.getScrollY() != targetScrollY) {
                    v.scrollTo(targetScrollX, targetScrollY);
                }
            });
        }
        Prop alpha = node.prop(PROP_ALPHA);
        // alpha≈0 通常来自入场动画起始帧；宿主不跑 guest 动画器，直接采用 0
        // 会让整块内容永久透明（实测首帧只剩窗口背景灰块）。基础 UI 口径：
        // 0 视作"未开始动画"，按可见物化；非零沿用 guest 值。
        if (alpha != null && alpha.f > 0.01f
                && Math.abs(v.getAlpha() - alpha.f) > 0.001f) {
            v.setAlpha(Math.max(0f, Math.min(alpha.f, 1f)));
        }
        Prop tr = node.prop(PROP_TRANSLATION);
        if (tr != null && (v.getTranslationX() != tr.rect[0]
                || v.getTranslationY() != tr.rect[1])) {
            v.setTranslationX(tr.rect[0]);
            v.setTranslationY(tr.rect[1]);
        }
        Prop scale = node.prop(PROP_SCALE);
        if (scale != null) {
            float sx = scale.rect[0] / 4096.0f;
            float sy = scale.rect[1] / 4096.0f;
            if (Math.abs(v.getScaleX() - sx) > 0.001f) v.setScaleX(sx);
            if (Math.abs(v.getScaleY() - sy) > 0.001f) v.setScaleY(sy);
        }
        Prop rotation = node.prop(PROP_ROTATION);
        if (rotation != null && Math.abs(v.getRotation() - rotation.f) > 0.01f) {
            v.setRotation(rotation.f);
        }
        Prop elevation = node.prop(PROP_ELEVATION);
        if (elevation != null && Math.abs(v.getElevation() - elevation.f) > 0.01f) {
            v.setElevation(elevation.f);
        }
        Prop translationZ = node.prop(PROP_TRANSLATION_Z);
        if (translationZ != null
                && Math.abs(v.getTranslationZ() - translationZ.f) > 0.01f) {
            v.setTranslationZ(translationZ.f);
        }
        Prop focusable = node.prop(PROP_FOCUSABLE);
        if (focusable != null) {
            boolean isFocusable = focusable.asInt() != 0;
            v.setFocusable(isFocusable);
            // The guest view supplies its own focus skin/ring. Android's default focus
            // highlight would render as a second, nested border.
            v.setDefaultFocusHighlightEnabled(false);
        }
        Prop contentDescription = node.prop(PROP_CONTENT_DESCRIPTION);
        if (contentDescription != null && contentDescription.s != null) {
            v.setContentDescription(contentDescription.s);
        }
        Prop enabled = node.prop(PROP_ENABLED);
        if (enabled != null && v.isEnabled() != (enabled.asInt() != 0)) {
            v.setEnabled(enabled.asInt() != 0);
        }
        Prop selected = node.prop(PROP_SELECTED);
        if (selected != null && v.isSelected() != (selected.asInt() != 0)) {
            v.setSelected(selected.asInt() != 0);
        }
        Prop activated = node.prop(PROP_ACTIVATED);
        if (activated != null && v.isActivated() != (activated.asInt() != 0)) {
            v.setActivated(activated.asInt() != 0);
        }
        Prop accessibilityImportance = node.prop(PROP_ACCESSIBILITY_IMPORTANCE);
        if (accessibilityImportance != null
                && v.getImportantForAccessibility() != accessibilityImportance.asInt()) {
            v.setImportantForAccessibility(accessibilityImportance.asInt());
        }
        Prop liveRegion = node.prop(PROP_ACCESSIBILITY_LIVE_REGION);
        if (liveRegion != null
                && v.getAccessibilityLiveRegion() != liveRegion.asInt()) {
            v.setAccessibilityLiveRegion(liveRegion.asInt());
        }
        Prop fitsSystemWindows = node.prop(PROP_FITS_SYSTEM_WINDOWS);
        if (fitsSystemWindows != null
                && v.getFitsSystemWindows() != (fitsSystemWindows.asInt() != 0)) {
            v.setFitsSystemWindows(fitsSystemWindows.asInt() != 0);
        }
        Prop nextUp = node.prop(PROP_NEXT_FOCUS_UP);
        if (nextUp != null) v.setNextFocusUpId(nextUp.asInt());
        Prop nextDown = node.prop(PROP_NEXT_FOCUS_DOWN);
        if (nextDown != null) v.setNextFocusDownId(nextDown.asInt());
        Prop nextLeft = node.prop(PROP_NEXT_FOCUS_LEFT);
        if (nextLeft != null) v.setNextFocusLeftId(nextLeft.asInt());
        Prop nextRight = node.prop(PROP_NEXT_FOCUS_RIGHT);
        if (nextRight != null) v.setNextFocusRightId(nextRight.asInt());
        Prop focused = node.prop(PROP_FOCUSED);
        if (focused != null) v.setSelected(focused.asInt() != 0);
        if (v instanceof ViewGroup) {
            Prop clipChildren = node.prop(PROP_CLIP_CHILDREN);
            if (clipChildren != null) {
                ((ViewGroup) v).setClipChildren(clipChildren.asInt() != 0);
            }
        }
    }

    private void applyGuestCanvasDraw(View view, Node node) {
        Prop customDraw = node.prop(PROP_CUSTOM_DRAW);
        byte[] bytes = customDraw != null ? customDraw.bytes : null;
        byte[] applied = appliedGuestDraws.get(view);
        if (bytes == null || bytes.length == 0) {
            if (view.getForeground() instanceof HostGuestCanvasDrawable) {
                view.setForeground(null);
            }
            appliedGuestDraws.remove(view);
            return;
        }
        if (Arrays.equals(applied, bytes)) return;
        HostGuestCanvasDrawable drawable = HostGuestCanvasDrawable.decode(bytes);
        if (drawable != null) {
            view.setForeground(drawable);
            appliedGuestDraws.put(view, bytes);
        }
    }

    private static Drawable decodeGuestDrawable(byte[] encoded) {
        try {
            return decodeGuestDrawable(ByteBuffer.wrap(encoded).order(ByteOrder.LITTLE_ENDIAN));
        } catch (Throwable ignored) {
            return null;
        }
    }

    private static Bitmap decodeGuestPixels(byte[] encoded) {
        if (encoded == null || encoded.length < 8) return null;
        ByteBuffer in = ByteBuffer.wrap(encoded).order(ByteOrder.LITTLE_ENDIAN);
        int width = in.getInt();
        int height = in.getInt();
        if (width <= 0 || height <= 0 || (long) width * height > 16777216
                || in.remaining() < width * height * 4) {
            return null;
        }
        int[] pixels = new int[width * height];
        for (int i = 0; i < pixels.length; i++) pixels[i] = in.getInt();
        Bitmap bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        bitmap.setPixels(pixels, 0, width, 0, 0, width, height);
        return bitmap;
    }

    private static Drawable decodeGuestDrawable(ByteBuffer in) {
        int kind = in.get() & 0xFF;
        if (kind == 1) {
            return new ColorDrawable(in.getInt());
        }
        if (kind == 2) {
            int shape = in.getInt();
            int orientation = in.getInt();
            int color = in.getInt();
            int colorCount = in.getInt();
            int[] colors = new int[Math.max(0, colorCount)];
            for (int i = 0; i < colorCount; i++) colors[i] = in.getInt();
            float cornerRadius = in.getFloat();
            int radiusCount = in.getInt();
            float[] radii = new float[Math.max(0, radiusCount)];
            for (int i = 0; i < radiusCount; i++) radii[i] = in.getFloat();
            int strokeWidth = in.getInt();
            int strokeColor = in.getInt();
            in.getFloat(); // dash width
            in.getFloat(); // dash gap

            GradientDrawable.Orientation[] orientations =
                    GradientDrawable.Orientation.values();
            GradientDrawable drawable = new GradientDrawable(
                    orientations[Math.max(0, Math.min(orientation, orientations.length - 1))],
                    colorCount > 0 ? colors : null);
            drawable.setShape(shape);
            if (colorCount == 0) drawable.setColor(color);
            drawable.setCornerRadius(cornerRadius);
            if (radiusCount == 8) drawable.setCornerRadii(radii);
            if (strokeWidth > 0) drawable.setStroke(strokeWidth, strokeColor);
            return drawable;
        }
        if (kind == 3) {
            int state = in.get() & 0xFF;
            Drawable base = decodeGuestDrawable(in);
            Drawable focusLayer = decodeGuestDrawable(in);
            Drawable pickedLayer = decodeGuestDrawable(in);
            Drawable pickedFocusLayer = decodeGuestDrawable(in);
            return new HostFocusSkinDrawable(base, focusLayer, pickedLayer,
                    pickedFocusLayer, state);
        }
        return null;
    }

    /** guest FocusSkinDrawable 的四层宿主投影；状态切换不依赖下一帧快照。 */
    private static final class HostFocusSkinDrawable extends Drawable {
        private final Drawable base;
        private final Drawable focusLayer;
        private final Drawable pickedLayer;
        private final Drawable pickedFocusLayer;
        private boolean focused;
        private final boolean picked;
        private boolean pressed;

        HostFocusSkinDrawable(Drawable base, Drawable focusLayer,
                              Drawable pickedLayer, Drawable pickedFocusLayer,
                              int initialState) {
            this.base = base;
            this.focusLayer = focusLayer;
            this.pickedLayer = pickedLayer;
            this.pickedFocusLayer = pickedFocusLayer;
            this.focused = (initialState & 1) != 0;
            this.picked = (initialState & 2) != 0;
            this.pressed = (initialState & 4) != 0;
        }

        @Override
        public boolean isStateful() {
            return true;
        }

        @Override
        protected boolean onStateChange(int[] state) {
            boolean nextFocused = false;
            boolean nextPressed = false;
            for (int value : state) {
                if (value == android.R.attr.state_focused
                        || value == android.R.attr.state_selected) nextFocused = true;
                if (value == android.R.attr.state_pressed) nextPressed = true;
            }
            if (nextFocused == focused && nextPressed == pressed) return false;
            focused = nextFocused;
            pressed = nextPressed;
            invalidateSelf();
            return true;
        }

        @Override
        public void draw(Canvas canvas) {
            if (base != null) base.draw(canvas);
            Drawable top = currentTop();
            if (top != null) top.draw(canvas);
        }

        @Override
        protected void onBoundsChange(Rect bounds) {
            setLayerBounds(base, bounds);
            setLayerBounds(focusLayer, bounds);
            setLayerBounds(pickedLayer, bounds);
            setLayerBounds(pickedFocusLayer, bounds);
        }

        @Override
        public void setAlpha(int alpha) {
            setLayerAlpha(base, alpha);
            setLayerAlpha(focusLayer, alpha);
            setLayerAlpha(pickedLayer, alpha);
            setLayerAlpha(pickedFocusLayer, alpha);
        }

        @Override
        public void setColorFilter(ColorFilter colorFilter) {
            setLayerColorFilter(base, colorFilter);
            setLayerColorFilter(focusLayer, colorFilter);
            setLayerColorFilter(pickedLayer, colorFilter);
            setLayerColorFilter(pickedFocusLayer, colorFilter);
        }

        @Override
        public int getOpacity() {
            return PixelFormat.TRANSLUCENT;
        }

        @Override
        public boolean getPadding(Rect padding) {
            padding.set(0, 0, 0, 0);
            return false;
        }

        private Drawable currentTop() {
            boolean lit = focused || pressed;
            if (picked) {
                return lit && pickedFocusLayer != null
                        ? pickedFocusLayer
                        : (pickedLayer != null ? pickedLayer : focusLayer);
            }
            return lit ? focusLayer : null;
        }

        private static void setLayerBounds(Drawable layer, Rect bounds) {
            if (layer != null) layer.setBounds(bounds);
        }

        private static void setLayerAlpha(Drawable layer, int alpha) {
            if (layer != null) layer.setAlpha(alpha);
        }

        private static void setLayerColorFilter(Drawable layer, ColorFilter filter) {
            if (layer != null) layer.setColorFilter(filter);
        }
    }

    // ---- VideoView 桥接（guest setVideoPath/seekTo/start -> 宿主真播放）----

    private void applyVideoProps(VideoView vv, Node node) {
        Prop path = node.prop(PROP_VIDEO_PATH);
        if (path != null && path.s != null && !path.s.isEmpty()) {
            String prev = appliedVideoPath.get(node.objectId);
            if (!path.s.equals(prev)) {
                String resolved = mediaResolver != null ? mediaResolver.resolve(path.s) : path.s;
                if (resolved != null) {
                    vv.setVideoPath(resolved);
                    appliedVideoPath.put(node.objectId, path.s);
                }
            }
        }
        Prop seek = node.prop(PROP_VIDEO_SEEK);
        if (seek != null && seek.asInt() > 0) vv.seekTo(seek.asInt());
        Prop playing = node.prop(PROP_VIDEO_PLAYING);
        if (playing != null) {
            if (playing.asInt() != 0) vv.start();
            else vv.pause();
        }
    }

    private void wireClick(final View v, final Node node) {
        final int objectId = node.objectId;
        v.setOnFocusChangeListener((changed, hasFocus) -> {
            // 宿主焦点是即时状态；不要等下一轮 guest patch 才更新 selected，
            // 否则旧焦点环和新落点会在两帧之间同时保留。
            v.setSelected(hasFocus);
            v.refreshDrawableState();
            try {
                String status = input.focus(objectId, hasFocus);
                Log.i(TAG, "host focus objectId=" + objectId + " focused=" + hasFocus
                        + " -> " + status);
            } catch (Throwable t) {
                Log.w(TAG, "host focus dispatch failed objectId=" + objectId, t);
            }
        });
        // 交互回灌面（与 click 独立）：文本键入 / SeekBar 拖拽 / 长按。
        wireEditTextBackflow(v, objectId);
        wireSeekBackflow(v, objectId);
        wireRatingBackflow(v, objectId);
        wireLongClick(v, node, objectId);
        wireDrawerBackflow(v, objectId);
        if (v instanceof HostSpinner) {
            return;
        }
        if (v instanceof AdapterView) {
            Prop hasItemClick = node.prop(PROP_HAS_ITEM_CLICK);
            Prop hasClick = node.prop(PROP_HAS_CLICK);
            final AdapterView<?> adapterView = (AdapterView<?>) v;
            // ExpandableListView handles row taps in the guest through its
            // group/child click paths, which are not AdapterView item-listener
            // fields and therefore do not set PROP_HAS_ITEM_CLICK.
            boolean expandableList = node.className != null
                    && node.className.endsWith("ExpandableListView");
            if (expandableList
                    || (hasItemClick != null && hasItemClick.asInt() != 0)
                    || (hasClick != null && hasClick.asInt() != 0)) {
                adapterView.setOnItemClickListener((parent, view, position, id) ->
                        dispatchAdapterClick(objectId, position, id));
            } else {
                adapterView.setOnItemClickListener(null);
            }
            return;
        }
        Prop hasClick = node.prop(PROP_HAS_CLICK);
        if (hasClick == null || hasClick.asInt() == 0) {
            // AOSP 命中语义：没有 click listener 的 View 不消费触摸。此前对
            // 每个物化 View 都 setClickable(true)，导致全屏透明 overlay_container
            // 与行内 TextView 抢走点击并注入错误节点（重试/底部导航全失效）。
            // 只在状态确实需要复位时才动（patch 每帧会走到这里；无谓的
            // setOnClickListener/setClickable 会触发视图层级副作用）。
            if (v.isClickable() || v.hasOnClickListeners()) {
                v.setOnClickListener(null);
                v.setClickable(false);
            }
            return;
        }
        v.setClickable(true);
        v.setOnClickListener(new View.OnClickListener() {
            @Override
            public void onClick(View vv) {
                String status;
                try {
                    // 按快照 handle.object_id 回灌：mId 为 0 的视图（tab 容器/
                    // 自绘行）在 viewId 通道会撞到任意无 id 记录，派发到已回收
                    // 监听器（dirty reference InternalError）。
                    status = input.click(objectId);
                } catch (Throwable t) {
                    status = "error: " + t;
                }
                Log.i(TAG, "host click objectId=" + objectId + " -> " + status);
            }
        });
    }

    private void dispatchAdapterClick(int objectId, int position, long id) {
        String status;
        try {
            status = input.adapterClick(objectId, position, id);
        } catch (Throwable t) {
            status = "error: " + t;
        }
        Log.i(TAG, "host item-click objectId=" + objectId + " position=" + position
                + " -> " + status);
    }

    private void dispatchAdapterSelection(int objectId, int position) {
        String status;
        try {
            status = input.adapterSelection(objectId, position);
        } catch (Throwable t) {
            status = "error: " + t;
        }
        Log.i(TAG, "host adapter-selection objectId=" + objectId + " position=" + position
                + " -> " + status);
    }

    /** EditText 键入回灌：宿主文本变化 -> guest setText（内建再通知 TextWatcher）。 */
    private void wireEditTextBackflow(final View v, final int objectId) {
        if (!(v instanceof EditText)) return;
        if (!textWatchersInstalled.add(v)) return;
        ((EditText) v).addTextChangedListener(new TextWatcher() {
            @Override
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {
            }

            @Override
            public void onTextChanged(CharSequence s, int start, int before, int count) {
            }

            @Override
            public void afterTextChanged(Editable s) {
                if (suppressTextEvents.contains(v)) return;
                String text = s != null ? s.toString() : "";
                pendingHostEdits.put(v, android.os.SystemClock.uptimeMillis());
                String status;
                try {
                    status = input.text(objectId, text);
                } catch (Throwable t) {
                    status = "error: " + t;
                }
                Log.i(TAG, "host text objectId=" + objectId + " -> " + status);
            }
        });
    }

    /** SeekBar 拖拽回灌：fromUser 进度/起止跟踪 -> guest OnSeekBarChangeListener。 */
    private void wireSeekBackflow(final View v, final int objectId) {
        if (!(v instanceof SeekBar)) return;
        if (!seekListenersInstalled.add(v)) return;
        ((SeekBar) v).setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener() {
            @Override
            public void onProgressChanged(SeekBar bar, int progress, boolean fromUser) {
                if (!fromUser) return;  // 快照回写（setProgress）不回灌
                dispatchSeek(objectId, progress, 0);
            }

            @Override
            public void onStartTrackingTouch(SeekBar bar) {
                dispatchSeek(objectId, bar.getProgress(), 1);
            }

            @Override
            public void onStopTrackingTouch(SeekBar bar) {
                dispatchSeek(objectId, bar.getProgress(), 2);
            }
        });
    }

    private void dispatchSeek(int objectId, int progress, int phase) {
        String status;
        try {
            status = input.seek(objectId, progress, phase);
        } catch (Throwable t) {
            status = "error: " + t;
        }
        Log.i(TAG, "host seek objectId=" + objectId + " phase=" + phase
                + " value=" + progress + " -> " + status);
    }

    /** RatingBar 拖星回灌：fromUser 评分变化 -> guest OnRatingBarChangeListener。 */
    private void wireRatingBackflow(final View v, final int objectId) {
        if (!(v instanceof RatingBar)) return;
        if (!ratingListenersInstalled.add(v)) return;
        ((RatingBar) v).setOnRatingBarChangeListener((bar, rating, fromUser) -> {
            if (!fromUser || suppressRatingEvents.contains(v)) return;
            dispatchRating(objectId, Math.round(rating * 1000f));
        });
    }

    private void dispatchRating(int objectId, int milliRating) {
        String status;
        try {
            status = input.rating(objectId, milliRating);
        } catch (Throwable t) {
            status = "error: " + t;
        }
        Log.i(TAG, "host rating objectId=" + objectId + " milli=" + milliRating
                + " -> " + status);
    }

    /** 长按回灌：仅在 guest 登记了 OnLongClickListener 时安装（避免吞手势）。 */
    private void wireLongClick(final View v, final Node node, final int objectId) {
        Prop hasLong = node.prop(PROP_HAS_LONG_CLICK);
        boolean wanted = hasLong != null && hasLong.asInt() != 0;
        if (!wanted) {
            if (longClickInstalled.remove(v)) v.setOnLongClickListener(null);
            return;
        }
        if (!longClickInstalled.add(v)) return;
        v.setOnLongClickListener(new View.OnLongClickListener() {
            @Override
            public boolean onLongClick(View vv) {
                String status;
                try {
                    status = input.longClick(objectId);
                } catch (Throwable t) {
                    status = "error: " + t;
                }
                Log.i(TAG, "host long-click objectId=" + objectId + " -> " + status);
                return true;
            }
        });
    }

    /** DrawerLayout 手势开合回灌：宿主原生手势/遮罩点击 -> guest DrawerListener。 */
    private void wireDrawerBackflow(final View v, final int objectId) {
        if (!(v instanceof androidx.drawerlayout.widget.DrawerLayout)) return;
        if (!drawerListenersInstalled.add(v)) return;
        ((androidx.drawerlayout.widget.DrawerLayout) v).addDrawerListener(
                new androidx.drawerlayout.widget.DrawerLayout.SimpleDrawerListener() {
                    @Override
                    public void onDrawerOpened(View drawerView) {
                        dispatchDrawer(v, objectId, true);
                    }

                    @Override
                    public void onDrawerClosed(View drawerView) {
                        dispatchDrawer(v, objectId, false);
                    }
                });
    }

    private void dispatchDrawer(View drawerLayout, int objectId, boolean open) {
        if (suppressDrawerEvents.contains(drawerLayout)) return;
        // 快照驱动的开合在动画结束后会回调一次同态事件：不当作用户手势回灌，
        // 否则 guest 侧状态机被自己的动作回声扰动（一次丢弃即可，后续手势照常）。
        Boolean last = drawerLastApplied.remove(drawerLayout);
        if (last != null && last == open) return;
        String status;
        try {
            status = input.drawer(objectId, open);
        } catch (Throwable t) {
            status = "error: " + t;
        }
        Log.i(TAG, "host drawer objectId=" + objectId + " open=" + open + " -> " + status);
    }

    // ---- 增量 patch ----

    private void applyOps(List<PatchOp> ops) {
        for (PatchOp op : ops) {
            switch (op.op) {
                case PATCH_ADD: {
                    // 同一 objectId 重加（快照/patch 交叠）：先摘掉旧视图，
                    // 否则旧实例留在父容器里与新实例重叠（位置/点击错乱根因）。
                    View prev = views.get(op.objectId);
                    Node prevNode = nodes.get(op.objectId);
                    if (prev != null) {
                        removeFromGuestParent(op.objectId, prev,
                                prevNode != null ? prevNode.parentId : op.parentId);
                        if (prev.getParent() instanceof ViewGroup
                                && !(prev.getParent() instanceof GuestChildContainer)) {
                            ((ViewGroup) prev.getParent()).removeView(prev);
                        }
                    }
                    Node node = new Node();
                    node.objectId = op.objectId;
                    node.parentId = op.parentId;
                    node.childIndex = op.childIndex;
                    node.guestViewId = op.guestViewId;
                    node.className = op.className;
                    node.props.addAll(op.props);
                    nodes.put(node.objectId, node);
                    View v = materializeLeaf(node);
                    views.put(node.objectId, v);
                    View parent = views.get(node.parentId);
                    Node parentNode = nodes.get(node.parentId);
                    if (parent != null) {
                        attach(parent, v, node, parentNode);
                    } else if (!nodes.containsKey(node.parentId)) {
                        // 窗口根（parent_id = kNoObject = -1）：Dialog / PopupWindow
                        // 内容树作为叠加根挂到 wrapper（宿主不知道窗口对象）。
                        UiBridgeHostLayouts.Frame wrapper = ensureOverlayWrapper();
                        Prop dim = node.prop(PROP_WINDOW_DIM);
                        if (dim != null && dim.f > 0f) {
                            View scrim = makeScrim(dim.f);
                            dialogScrims.put(node.objectId, scrim);
                            wrapper.addView(scrim, new ViewGroup.MarginLayoutParams(
                                    ViewGroup.LayoutParams.MATCH_PARENT,
                                    ViewGroup.LayoutParams.MATCH_PARENT));
                        }
                        Prop popup = node.prop(PROP_WINDOW_POPUP_TOKEN);
                        if (popup != null && popup.asInt() > 0) {
                            View dismissLayer = makePopupDismissLayer(popup.asInt());
                            dialogScrims.put(node.objectId, dismissLayer);
                            wrapper.addView(dismissLayer, new ViewGroup.MarginLayoutParams(
                                    ViewGroup.LayoutParams.MATCH_PARENT,
                                    ViewGroup.LayoutParams.MATCH_PARENT));
                            v.setElevation(dpToPx(8));
                        }
                        wrapper.addView(v, absoluteLayoutParams(node));
                        Prop rb = node.prop(PROP_BOUNDS);
                        Prop rd = node.prop(PROP_WINDOW_DIM);
                        Log.i(TAG, "patch add root id=" + node.objectId + " cls="
                                + node.className + " bounds="
                                + (rb != null ? rb.rect[0] + "," + rb.rect[1] + ","
                                        + rb.rect[2] + "," + rb.rect[3] : "none")
                                + " dim=" + (rd != null ? rd.f : -1f)
                                + " popupToken=" + (popup != null ? popup.asInt() : 0)
                                + " wrapperKids=" + wrapper.getChildCount()
                                + " v=" + v.getClass().getSimpleName());
                    }
                    break;
                }
                case PATCH_REMOVE: {
                    View v = views.remove(op.objectId);
                    Node removedNode = nodes.remove(op.objectId);
                    int parentId = removedNode != null ? removedNode.parentId : op.parentId;
                    removeFromGuestParent(op.objectId, v, parentId);
                    if (v != null && v.getParent() instanceof ViewGroup
                            && !(v.getParent() instanceof GuestChildContainer)) {
                        ((ViewGroup) v.getParent()).removeView(v);
                    }
                    View scrim = dialogScrims.remove(op.objectId);
                    if (scrim != null && scrim.getParent() instanceof ViewGroup) {
                        ((ViewGroup) scrim.getParent()).removeView(scrim);
                    }
                    if (v == root) root = null;
                    break;
                }
                case PATCH_UPDATE: {
                    Node node = nodes.get(op.objectId);
                    View v = views.get(op.objectId);
                    if (node == null || v == null) {
                        Log.w(TAG, "update on unknown node " + op.objectId);
                        break;
                    }
                    for (Prop p : op.props) {
                        boolean replaced = false;
                        for (Prop have : node.props) {
                            if (have.key == p.key) {
                                have.type = p.type;
                                have.i = p.i;
                                have.f = p.f;
                                have.s = p.s;
                                have.bytes = p.bytes;
                                System.arraycopy(p.rect, 0, have.rect, 0, 4);
                                replaced = true;
                                break;
                            }
                        }
                        if (!replaced) node.props.add(p);
                    }
                    if (op.guestViewId != -1) node.guestViewId = op.guestViewId;
                    applyProps(v, node);
                    wireClick(v, node);
                    // bounds 变更：有几何 -> guest 绝对布局；无几何 -> 宿主布局。
                    // 仅当布局参数实际变化才 setLayoutParams（每帧无谓 requestLayout
                    // 会让 AutoCompleteTextView 下拉等浮层随全局布局反复重排）。
                    if (v.getParent() instanceof ScrollView) {
                        // ScrollView content was sized from its guest measured/layout
                        // intent during attach. Generic absolute geometry would collapse
                        // an initially unresolved content node back to wrap_content.
                        int contentHeight = scrollContentHeight(node);
                        ViewGroup.LayoutParams params = v.getLayoutParams();
                        if (contentHeight > 0 && params != null
                                && params.height != contentHeight) {
                            params.height = contentHeight;
                            v.setLayoutParams(params);
                        }
                        break;
                    }
                    if (v.getParent() instanceof HorizontalScrollView) {
                        int contentWidth = scrollContentWidth(node);
                        ViewGroup.LayoutParams params = v.getLayoutParams();
                        if (contentWidth > 0 && params != null && params.width != contentWidth) {
                            params.width = contentWidth;
                            v.setLayoutParams(params);
                        }
                        break;
                    }
                    Prop bounds = node.prop(PROP_BOUNDS);
                    if (bounds != null && v.getLayoutParams() instanceof ViewGroup.MarginLayoutParams) {
                        ViewGroup.MarginLayoutParams lp =
                                (ViewGroup.MarginLayoutParams) v.getLayoutParams();
                        int nw;
                        int nh;
                        int nl;
                        int nt;
                        int nr = lp.rightMargin;
                        int nb = lp.bottomMargin;
                        int w = bounds.rect[2] - bounds.rect[0];
                        int h = bounds.rect[3] - bounds.rect[1];
                        if (w > 0 && h > 0) {
                            if (v instanceof HostRadioGroup || v instanceof Switch
                                    || v instanceof ToggleButton || v instanceof CheckedTextView
                                    || v instanceof SeekBar || v instanceof RatingBar
                                    || v instanceof HostSpinner) {
                                nl = lp.leftMargin;
                                nt = lp.topMargin;
                                nw = lp.width;
                                nh = lp.height;
                                absoluteViews.remove(v);
                            } else {
                                // 父容器相对坐标：bounds.left/top 即宿主 margin。
                                nl = bounds.rect[0];
                                nt = bounds.rect[1];
                                nw = w;
                                nh = h;
                                absoluteViews.put(v, Boolean.TRUE);
                            }
                        } else {
                            Prop glp = node.prop(PROP_LAYOUT_PARAMS);
                            Prop measured = node.prop(PROP_MEASURED);
                            Prop margins = node.prop(PROP_LAYOUT_MARGINS);
                            int gw = glp != null ? glp.rect[0] : 0;
                            int gh = glp != null ? glp.rect[1] : 0;
                            int mw = measured != null ? measured.rect[0] : 0;
                            int mh = measured != null ? measured.rect[1] : 0;
                            Prop weight = node.prop(PROP_LAYOUT_WEIGHT);
                            float wv = weight != null ? weight.f : 0f;
                            boolean weightedLinear = wv > 0
                                    && v.getParent() instanceof UiBridgeHostLayouts.Linear;
                            if (weightedLinear) childWeight.put(v, wv);
                            else childWeight.remove(v);
                            nw = weightedLinear && gw == 0 ? 0 : lpDimension(gw, mw);
                            nh = weightedLinear && gh == 0 ? 0 : lpDimension(gh, mh);
                            if (margins != null) {
                                nl = margins.rect[0];
                                nt = margins.rect[1];
                                nr = margins.rect[2];
                                nb = margins.rect[3];
                            } else {
                                nl = 0;
                                nt = 0;
                            }
                            Prop grav = node.prop(PROP_LAYOUT_GRAVITY);
                            if (grav != null) childGravity.put(v, grav.asInt());
                            absoluteViews.remove(v);
                        }
                        if (lp.width != nw || lp.height != nh || lp.leftMargin != nl
                                || lp.topMargin != nt || lp.rightMargin != nr
                                || lp.bottomMargin != nb) {
                            lp.width = nw;
                            lp.height = nh;
                            lp.leftMargin = nl;
                            lp.topMargin = nt;
                            lp.rightMargin = nr;
                            lp.bottomMargin = nb;
                            v.setLayoutParams(lp);
                        }
                    }
                    break;
                }
                default:
                    Log.w(TAG, "unknown patch op " + op.op);
                    break;
            }
        }
    }

    private void removeFromGuestParent(int objectId, View child, int parentId) {
        View parent = views.get(parentId);
        if (parent instanceof GuestChildContainer) {
            ((GuestChildContainer) parent).removeGuestChild(objectId, child);
        }
    }

}
