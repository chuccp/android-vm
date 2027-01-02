// UI 桥接协议面（P1，docs 09 章 18.3 桥轨形制）：guest View 树快照/patch +
// draw 命令流的协议数据形、序列化、revision 管理与 viewId 映射。
//
// 通用 framework 桥接形态预留（View 只是第一类）：
//   HostHandle = {object_id, kind}——kind 当前为 kView，
//   后续 Context 服务/Window/资源等非 View framework 对象复用同一句柄/属性/patch
//   编码（PropValue 泛型值 + PropKey 扩展点），无需改协议骨架。
//
// 线格式（小端）：
//   Envelope := magic "UIBR" u32 | u16 version | u8 kind | u8 reserved
//              | u32 revision | u32 snapshot_bytes | u32 draw_bytes
//              | snapshot 段 | draw 段
//   kind: 1 = 全量快照（新基线），2 = 增量 patch（base_revision -> revision）
// Host presenter 声明依赖 VM 对象类型；宿主物化器（Java）按同一线格式解析。
#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <memory>
#include <vector>

#include "bridge/bridge.h"
#include "render_contract/draw_model.h"
#include "model/app_window.h"

namespace nestvm::bridge {

// ---- 通用宿主对象句柄（framework 桥接通用形）----

enum class HostObjectKind : uint8_t {
  kView = 1,  // android.view.View family; the only currently implemented kind.
};

struct HostHandle {
  uint32_t object_id = 0;
  HostObjectKind kind = HostObjectKind::kView;
};

// ---- 属性（通用类型编码；后续对象族复用同一值形）----

enum class PropType : uint8_t {
  kInt = 1,
  kFloat = 2,
  kBool = 3,
  kString = 4,
  kRect = 5,   // (l,t,r,b) 4×i32
  kPoint = 6,  // (x,y) 2×i32
  kHandle = 7, // HostHandle（宿主对象互引）
  kBytes = 8,  // u32 len + bytes（资源文件字节；APK 图元出画面）
};

enum PropKey : uint16_t {
  kPropText = 1,              // kString  — mText
  kPropVisibility = 2,        // kInt     — mVisibility（0/4/8 同 Android）
  kPropBounds = 3,            // kRect    — mLeft/mTop/mRight/mBottom
  kPropPadding = 4,           // kRect    — mPadding{Left,Top,Right,Bottom}
  kPropTextSize = 5,          // kFloat   — mTextSize
  kPropTextColor = 6,         // kInt     — mTextColor（ARGB）
  kPropBackgroundColor = 7,   // kInt     — mBackgroundColor（ARGB）
  kPropAlpha = 8,             // kFloat   — mAlpha
  kPropScroll = 9,            // kPoint   — mScrollX/mScrollY
  kPropMeasured = 10,         // kPoint   — mMeasuredWidth/mMeasuredHeight
  kPropLayoutParams = 11,     // kPoint   — mLayoutParams.width/height
  kPropHasClickListener = 12, // kBool    — 桥接登记的 guest listener 存在
  kPropTranslation = 13,      // kPoint   — mTranslationX/mTranslationY
  kPropGravity = 14,          // kInt     — mGravity（资源布局 text/容器 gravity）
  kPropImageResource = 15,    // kInt     — ImageView.mImageResource（APK 资源 id）
  kPropImageBytes = 16,       // kBytes   — 资源字节（APK 内 PNG 等；宿主解码出画）
  kPropProgress = 17,         // kInt     — ProgressBar.mProgress
  kPropVideoPath = 18,        // kString  — VideoView.mVideoPath（宿主真播放）
  kPropVideoSeek = 19,        // kInt     — VideoView.mVideoSeek
  kPropVideoPlaying = 20,     // kBool    — VideoView.mVideoPlaying
  // 布局面（traversal 未收敛时宿主 measure/layout 的输入；已收敛时仅作辅助）。
  kPropLayoutGravity = 21,    // kInt     — ViewGroup.LayoutParams.gravity
  kPropOrientation = 22,      // kInt     — LinearLayout.mOrientation（0 H / 1 V）
  kPropLayoutMargins = 23,    // kRect    — LayoutParams 四边 margin
  kPropLayoutWeight = 24,     // kFloat   — LinearLayout$LayoutParams.weight
  kPropLayoutKind = 25,       // kInt     — 1 Linear / 2 Frame / 3 Relative /
                              //            4 ScrollView / 0 其他（宿主布局语义）
  kPropWindowDim = 26,        // kFloat   — 窗口根 dim（Dialog 叠加层遮罩 0..1；
                              //            仅额外根携带，宿主据此加 scrim）
  kPropChecked = 27,          // kBool    — CompoundButton/CheckedTextView.mChecked
                              //            （宿主 CheckBox/RadioButton/ToggleButton/Switch）
  kPropHasLongClickListener = 28, // kBool — 桥接登记的 guest OnLongClickListener 存在
                              //            （宿主据此装 long-click 回灌；缺省不装，
                              //             避免吞掉 ScrollView/ListView 的长按手势）
  kPropRating = 29,           // kFloat   — RatingBar.mRating（宿主原生星级）
  kPropNumStars = 30,         // kInt     — RatingBar.mNumStars
  kPropDrawerOpen = 31,       // kBool    — DrawerLayout.mDrawerOpen（guest 开合态；
                              //            宿主真 androidx DrawerLayout 联动，
                              //            宿主手势开合经回灌通道反向同步）
  kPropSubtitle = 32,         // kString  — Toolbar.mSubtitle
  kPropNavClick = 33,         // kBool    — Toolbar.mNavigationClickListener 非空
                              //            （宿主装汉堡导航按钮，点击经点击通道回灌）
  kPropMenuItems = 34,        // kString  — Toolbar 菜单项标题（\n 连接；
                              //            宿主真 Toolbar 程序化重建菜单）
  kPropSuggestions = 35,      // kString  — AutoCompleteTextView.mSuggestions
                              //            （\n 连接；宿主真控件重建下拉项）
  kPropDate = 36,             // kRect    — DatePicker mYear/mMonth/mDay
  kPropTime = 37,             // kPoint   — TimePicker mHour/mMinute
  kPropWindowPopupToken = 38, // kInt     — PopupWindow 叠加根身份（>0；宿主物化
                              //            浮层卡片 + 外点关闭回灌
                              //            nativeDispatchPopupEvent(token,1,0)）
  kPropPagerItem = 39,        // kInt     — ViewPager2 current item
  kPropRadioCheckedId = 40,   // kInt     — RadioGroup checked child id
  kPropGridColumns = 41,      // kInt     — GridView column count
  kPropHasItemClick = 42,     // kBool    — AdapterView item-click listener present
  kPropAdapterItems = 43,     // kString  — adapter item labels (newline separated)
  kPropAdapterSelection = 44, // kInt     — AdapterView selected position
  kPropBackgroundResource = 45, // kInt   — XML background drawable resource id
  kPropTextStyle = 46,        // kInt     — Typeface style (bold/italic bits)
  kPropFontFamily = 47,       // kString  — TextView font family
  kPropBackgroundTint = 48,   // kInt     — View background tint ARGB
  kPropAccentColor = 49,      // kInt     — guest theme colorAccent ARGB
  kPropNavIcon = 50,          // kBool    — Toolbar navigation icon explicitly set
  kPropBackgroundDrawable = 51, // kBytes — dynamic background drawable spec
  kPropFocused = 52,          // kBool    — View has guest focus
  kPropFocusable = 53,        // kBool    — View is focusable
  kPropScale = 54,            // kPoint   — scaleX/scaleY fixed 4096
  kPropTextSpans = 55,        // kBytes   — CharSequence span runs
  kPropIncludeFontPadding = 56, // kBool  — TextView includeFontPadding
  kPropLineSpacing = 57,      // kBytes   — spacing extra + multiplier (2 x f32)
  kPropLetterSpacing = 58,    // kFloat   — TextView letterSpacing
  kPropImagePixels = 59,      // kBytes   — width,height,ARGB pixels
  kPropImageScaleType = 60,   // kInt     — ImageView.ScaleType ordinal
  kPropImageRadii = 61,       // kBytes   — 8 float view-space radii
  kPropClipChildren = 62,     // kBool    — ViewGroup clipChildren
  kPropNextFocusUp = 64,      // int      — View.getNextFocusUpId()
  kPropNextFocusDown = 65,    // int      — View.getNextFocusDownId()
  kPropNextFocusLeft = 66,    // int      — View.getNextFocusLeftId()
  kPropNextFocusRight = 67,   // int      — View.getNextFocusRightId()
  kPropCustomDraw = 68,       // kBytes   — guest View 自身 onDraw 的局部命令流
  kPropIsViewGroup = 69,      // kBool    — guest 类继承自 android.view.ViewGroup
  kPropRotation = 70,         // kFloat   — View rotation (degrees)
  kPropElevation = 71,        // kFloat   — View elevation
  kPropTranslationZ = 72,     // kFloat   — View translationZ
  kPropEnabled = 73,          // kBool    — View enabled
  kPropSelected = 74,         // kBool    — View selected
  kPropActivated = 75,        // kBool    — View activated
  kPropContentDescription = 76, // kString — View contentDescription
  kPropAccessibilityImportance = 77, // kInt — importantForAccessibility
  kPropAccessibilityLiveRegion = 78, // kInt — accessibilityLiveRegion
  kPropFitsSystemWindows = 79, // kBool — View fits system windows
  kPropTextClockTimeZone = 80,
  kPropTextClockFormat24 = 81,
  kPropTextClockFormat12 = 82,
  // 注意：属性 id 必须与同枚举内其它项唯一。此前误用 84，与 kPropViewInputType
  // 撞号，FindProp 读到的是 inputType（Toolbar 上恒为 0），tint 因此从未生效。
  kPropIconTint = 94,          // kInt     — Toolbar 溢出图标着色 ARGB（guest 侧
                               //            解析出的 ?attr/colorControlNormal 等价色）
  kPropDisplayedChild = 83,
  kPropViewInputType = 84,      // kInt — TextView.mInputType（IME 代理）
  kPropCheckable = 85,          // kBool — CompoundButton/CheckedTextView
  kPropSurfacePixels = 86,      // kBytes — SurfaceView/TextureView CPU buffer
  kPropMaxLines = 87,           // kInt — TextView.maxLines
  kPropEllipsize = 88,          // kInt — TextUtils.TruncateAt ordinal
  kPropProgressMax = 89,
  kPropOverscroll = 90,
  kPropGuestSurfaceObjectId = 91,
  kPropGuestSurfaceExternalActive = 92, // kBool — EGL writes the host Surface
  kPropHostViewHandle = 93,     // kInt — real host View registry handle
  kPropWindowOverlayToken = 95, // kInt — 宿主弹层桥 token（PopupWindow/Dialog）
  kPropWindowOutsideTap = 96,   // kBool — 弹层外点关闭语义（Dialog 取消态）
  kPropWindowId = 97,           // kInt — AppWindow.windowId
  kPropWindowType = 98,         // kInt — AppWindowType（Activity/Dialog/Popup）
  kPropIsImageView = 99,        // kBool — guest 类继承自 android.widget.ImageView
  kPropHint = 100,              // kString — TextView/EditText 提示文案
  kPropTextColorHint = 101,     // kInt — TextView/EditText hint 颜色 ARGB
  kPropImageTint = 102,         // kInt — ImageView image tint ARGB (android:tint / setColorFilter)
  kPropScrollAxisHint = 103,    // kInt — 0 none / 1 horizontal / 2 vertical（按 guest 类继承链判定，
                                //        覆盖 ZHTabLayout 等继承 HorizontalScrollView 的自定义容器）
  kPropCompoundDrawables = 104, // kBytes — TextView compound drawables:
                                //         6 x i32 [start, top, end, bottom, padding, tint]
  kPropCustomFont = 105,        // kString — 自定义字体文件绝对路径（Typeface.mFontFile）
  kPropOverlayDraw = 106,       // kBytes  — guest ViewGroup dispatchDraw 覆盖自绘命令流
  kPropIsWebView = 107,         // kBool   — guest 类继承自 android.webkit.WebView
  kPropWebViewSettings = 108,   // kInt    — WebSettings 语义位图（JS/DOM/wide/overview/zoom/images/gesture）
  kPropWebViewTextZoom = 109,   // kInt    — WebSettings.getTextZoom()
  kPropWebViewUserAgent = 110,  // kString — WebSettings.getUserAgentString()
  kPropWebViewScriptSeq = 111,  // kInt    — 待执行 JS 序号（loadUrl("javascript:")/evaluateJavascript）
  kPropWebViewScript = 112,     // kString — 最近一次待执行 JS 脚本
  kPropButtonDrawableResource = 113, // kInt — CompoundButton button drawable 资源 id（android:button）
  kPropForegroundDrawable = 114, // kBytes — View.mForeground Drawable 规格
  kPropForegroundDraw = 115,     // kBytes — View.mForeground 自绘命令流
  kPropIsSearchView = 116,       // kBool — guest 类继承自 android.widget.SearchView
  kPropIsSeekBar = 117,          // kBool — guest 类继承自 android.widget.SeekBar
  kPropIsProgressBar = 118,      // kBool — guest 类继承自 android.widget.ProgressBar
  kPropIsRatingBar = 119,        // kBool — guest 类继承自 android.widget.RatingBar
  kPropPlatformDefaultBackground = 120, // kBool — 平台控件构造器补建的默认背景
  kPropPivot = 121,             // kPoint — (pivot - center) fixed 4096
  kPropDatePickerMode = 122,    // kInt   — DatePicker mMode (1 spinner / 2 calendar)
  kPropTimePickerMode = 123,    // kInt   — TimePicker mMode (1 spinner / 2 clock)
  kPropThumbDrawableResource = 124,  // kInt — Switch mThumbResource
  kPropTrackDrawableResource = 125,  // kInt — Switch mTrackResource
  kPropSearchIconifiedByDefault = 126, // kBool — SearchView mIconifiedByDefault
  kPropCalendarFirstDayOfWeek = 127,    // kInt — CalendarView mFirstDayOfWeek
  kPropCalendarShowWeekNumber = 128,    // kBool — CalendarView mShowWeekNumber
  kPropCalendarShownWeekCount = 129,    // kInt — CalendarView mShownWeekCount
  kPropCalendarSelectedWeekBg = 130,    // kInt — CalendarView mSelectedWeekBackgroundColor
  kPropCalendarFocusedMonthColor = 131, // kInt — CalendarView mFocusedMonthDateColor
  kPropCalendarUnfocusedMonthColor = 132, // kInt — CalendarView mUnfocusedMonthDateColor
  kPropCalendarSelectedDateBar = 133,   // kInt — CalendarView mSelectedDateVerticalBarColor
  kPropCalendarWeekDayColor = 134,      // kInt — CalendarView mWeekDayTextColor
};

struct PropValue {
  // POD 负载联合（i/f/rect/handle 按 type 互斥）：原布局同时保留全部字段，
  // PropValue 80B + Prop key 对齐后 88B/项；联合后 PropValue 64B、Prop 72B，
  // 每次快照构建的 props 堆写入与常驻同步减少 ~18%。
  union {
    int32_t i = 0;
    float f;
    int32_t rect[4];
    struct {
      uint32_t object_id;
      HostObjectKind kind;
    } handle;
  };
  std::string s;
  std::shared_ptr<const std::vector<uint8_t>> bytes;
  PropType type = PropType::kInt;
  PropValue() = default;

  static PropValue Int(int32_t v);
  static PropValue Float(float v);
  static PropValue Bool(bool v);
  static PropValue String(std::string v);
  static PropValue Rect(int32_t l, int32_t t, int32_t r, int32_t b);
  static PropValue Point(int32_t x, int32_t y);
  static PropValue Bytes(std::vector<uint8_t> v);
  static PropValue SharedBytes(std::shared_ptr<const std::vector<uint8_t>> v);
  bool operator==(const PropValue& o) const;
};

struct Prop {
  uint16_t key = 0;
  PropValue value;
};

// ---- View 节点（第一类 HostNode；字段态）----

constexpr uint32_t kNoObject = 0xFFFFFFFFu;

struct ViewNode {
  HostHandle handle;
  // Host binding generation. Normally 1 because StableViewId uses monotonic
  // Heap identities; the snapshot walker bumps it if an object_id is reused
  // for a different view (address-hash/collision fallback).
  uint32_t node_generation = 1;
  int32_t guest_view_id = -1; // guest mId（-1 = NO_ID）
  std::string class_name;     // "TextView" / "LinearLayout" / "ViewGroup" / "ImageView" / "View"
  uint32_t parent_id = kNoObject; // kNoObject = 根
  uint32_t child_index = 0;
  std::vector<Prop> props;
  std::vector<uint32_t> children; // 子节点 object_id（展开序追加）
};

class ViewSnapshotBuilder;

// Immutable capture of the Guest UI state at one consistency point. The
// snapshot owns only value data: it never references mutable Guest Java state
// or a raw VObject*. Construction goes through ViewSnapshotBuilder; public
// API is read-only.
// 复用已销毁快照的 ViewNode（保留 props/children/class_name 容量，清空内容）。
// 每帧 60fps 重建全量快照时避免数百节点 × 每节点 4~8KB 的 vector 反复
// new/delete；池为线程局部，只在同一构建线程（session UI 线程）内流转。
ViewNode AcquirePooledViewNode();

class ViewSnapshot {
 public:
  ViewSnapshot() = default;
  ViewSnapshot(const ViewSnapshot&) = default;
  ViewSnapshot& operator=(const ViewSnapshot&) = default;
  ViewSnapshot(ViewSnapshot&&) noexcept = default;
  ViewSnapshot& operator=(ViewSnapshot&&) noexcept;
  ~ViewSnapshot();

  uint32_t process_id() const { return process_id_; }
  uint64_t snapshot_id() const { return snapshot_id_; }
  uint64_t frame_token() const { return frame_token_; }
  uint64_t captured_at_nanos() const { return captured_at_nanos_; }
  uint32_t revision() const { return revision_; }
  const std::vector<ViewNode>& nodes() const { return nodes_; }
  const std::vector<session::AppWindow>& windows() const { return windows_; }
  const std::vector<std::array<int32_t, 4>>& damage() const { return damage_; }

 private:
  friend class ViewSnapshotBuilder;
  uint32_t process_id_ = 0;
  uint64_t snapshot_id_ = 0;
  uint64_t frame_token_ = 0;
  uint64_t captured_at_nanos_ = 0;
  uint32_t revision_ = 0;
  std::vector<ViewNode> nodes_;
  std::vector<session::AppWindow> windows_;
  std::vector<std::array<int32_t, 4>> damage_;
};

// Mutable construction surface for ViewSnapshot. Once Build() is called the
// resulting ViewSnapshot has no public mutators.
class ViewSnapshotBuilder {
 public:
  ViewSnapshotBuilder() = default;
  explicit ViewSnapshotBuilder(const ViewSnapshot& source)
      : process_id(source.process_id()),
        snapshot_id(source.snapshot_id()),
        frame_token(source.frame_token()),
        captured_at_nanos(source.captured_at_nanos()),
        revision(source.revision()),
        nodes(source.nodes()),
        windows(source.windows()),
        damage(source.damage()) {}

  uint32_t process_id = 0;
  uint64_t snapshot_id = 0;
  uint64_t frame_token = 0;
  uint64_t captured_at_nanos = 0;
  uint32_t revision = 0;
  std::vector<ViewNode> nodes;
  std::vector<session::AppWindow> windows;
  std::vector<std::array<int32_t, 4>> damage;

  ViewSnapshot Build() {
    ViewSnapshot snapshot;
    snapshot.process_id_ = process_id;
    snapshot.snapshot_id_ = snapshot_id;
    snapshot.frame_token_ = frame_token;
    snapshot.captured_at_nanos_ = captured_at_nanos;
    snapshot.revision_ = revision;
    // 属性按键稳定排序：FindProp 在快照/scene 构建的热路径上按 key 二分
    // 查找（每节点 30~60 个属性、每帧十余次查询），取代线性扫描；stable
    // 保证同 key 重复项的相对次序与插入序一致（FindProp 仍取首个）。
    // 原地稳定插入排序：节点属性通常 20~60 项且近乎有序，避免每帧每节点
    // 为 stable_sort 分配临时缓冲（每帧数百次堆分配）。
    for (ViewNode& node : nodes) {
      auto& props = node.props;
      for (size_t i = 1; i < props.size(); ++i) {
        Prop item = std::move(props[i]);
        size_t j = i;
        while (j > 0 && props[j - 1].key > item.key) {
          props[j] = std::move(props[j - 1]);
          --j;
        }
        props[j] = std::move(item);
      }
    }
    snapshot.nodes_ = std::move(nodes);
    snapshot.windows_ = std::move(windows);
    snapshot.damage_ = std::move(damage);
    return snapshot;
  }
};

// ---- 增量 patch ----

enum class PatchOpKind : uint8_t {
  kAdd = 1,    // 新增节点（props 全量；parent_id/child_index 定位）
  kRemove = 2, // 删除子树（按 object_id）
  kUpdate = 3, // 属性变更（props 只含变更项）
};

struct NodePatch {
  PatchOpKind op = PatchOpKind::kUpdate;
  HostHandle handle;
  int32_t guest_view_id = -1;
  std::string class_name; // kAdd 用
  uint32_t parent_id = kNoObject;
  uint32_t child_index = 0;
  std::vector<Prop> props;
};

struct ViewPatch {
  uint32_t base_revision = 0;
  uint32_t revision = 0;
  std::vector<NodePatch> ops;
};

// ---- draw 命令流（缝A：drawText/Rect/Bitmap/save/restore/矩阵进协议流）----
using render::DrawCommand;
using render::DrawOp;

// ---- 序列化 ----

// Envelope 编码（全量或 patch + draw 段）。
std::shared_ptr<const std::vector<uint8_t>> EncodeDrawStreamCached(
    const void* view, const std::vector<DrawCommand>& commands, bool overlay);

std::vector<uint8_t> SerializeFull(const ViewSnapshot& snap,
                                   const std::vector<DrawCommand>& draw);
std::vector<uint8_t> SerializePatch(const ViewPatch& patch,
                                    const std::vector<DrawCommand>& draw);
// 解码；失败返回 false（magic/version/长度校验）。
bool ParseEnvelope(const std::vector<uint8_t>& bytes, ViewSnapshot* full,
                   ViewPatch* patch, std::vector<DrawCommand>* draw,
                   uint32_t* revision, bool* is_patch);
// patch 应用到基线快照 -> 新快照（revision 取 patch.revision）。
bool ApplyPatch(const ViewSnapshot& base, const ViewPatch& patch, ViewSnapshot* out);
std::vector<DrawCommand> ParseDrawSegment(const uint8_t* data, uint32_t len);

// ---- revision 管理（全量/增量决策 + viewId 映射）----

class ViewTreeMirror {
 public:
  // 提交新树形 -> envelope 字节（首帧全量；之后增量，diff 膨胀（>全量）回退全量）。
  std::vector<uint8_t> Submit(const ViewSnapshot& next,
                              const std::vector<DrawCommand>& draw);
  uint32_t revision() const { return revision_; }
  const ViewSnapshot& last() const { return last_; }
  bool has_baseline() const { return has_baseline_; }
  void Reset();

 private:
  ViewSnapshot last_;
  bool has_baseline_ = false;
  uint32_t revision_ = 0;
};

// 全量 diff -> patch（无基线/差异过大由调用方回退全量）。
ViewPatch DiffSnapshots(const ViewSnapshot& base, const ViewSnapshot& next);

// viewId 映射（guest mId -> 桥内 object_id）。
std::map<int32_t, uint32_t> BuildViewIdMap(const ViewSnapshot& snap);
const ViewNode* FindByGuestId(const ViewSnapshot& snap, int32_t guest_view_id);

// ---- 缝A 记录 sink（bridge::DrawSink 实现体；协议流收集）----

using ProtocolDrawSink = render::DrawCommandRecorder;

// 全局记录 sink（协议 TU 加载时登记进 bridge::SetGlobalDrawSink；Canvas 构造
// 自动挂载）。未链接本 TU = 自绘轨零行为变化。
ProtocolDrawSink& GlobalProtocolSink();
ViewTreeMirror& GlobalViewTreeMirror();
// traversal 期间按 guest View 收集其自身 onDraw 的局部坐标命令；快照时随节点
// 导出，宿主以通用 Drawable 重放。调用方不按应用类名判断。
// 会话复位（镜像/命令流/映射清零；测试逐场景调用）。
void ResetUiBridgeProtocol();

}  // namespace nestvm::bridge
