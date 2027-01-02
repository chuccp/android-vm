package com.nestvm.host;

/** libnestvm.so 的 JNI contract 面（与 jni/runtime_contract.cpp 对应）。 */
public final class NativeBridge {
    private NativeBridge() {}

    static {
        System.loadLibrary("nestvm");
    }

    public static native String nativeVmVersion();

    public static native String nativeSocketDiag(int fd);

    /** 设置下一次启动该 APK 时使用的快捷方式 Intent（空串清除覆盖）。 */
    public static native void nativeSetPendingLaunchIntent(String apkPath, String action,
                                                            String data, String targetPackage,
                                                            String targetClass);


    // ---- 字体桥 worker 通道（guest fiber 不直接调宿主 JNI；见 FontBridge）----
    /** 阻塞取下一条字体请求（无请求休眠）；返回请求 id，0=退出。 */
    public static native long nativeFontNextRequest();

    public static native int nativeFontOp(long id);

    public static native int nativeFontStyle(long id);

    public static native float nativeFontSize(long id);

    public static native long nativeFontBase(long id);

    public static native String nativeFontString(long id);

    public static native String nativeFontText(long id);

    public static native void nativeFontComplete(long id, long handle, float width,
                                                 int[] metrics, boolean metricsOk);
    public static native void nativeFontCompleteText(long id, long handle, String text);
    public static native int nativeFontColor(long id);

    public static native int nativeFontAlign(long id);

    public static native float nativeFontX(long id);

    public static native float nativeFontY(long id);

    public static native int nativeFontWidth(long id);

    public static native int nativeFontHeight(long id);

    public static native float nativeFontScaleX(long id);

    public static native void nativeFontCompletePixels(long id, int[] pixels,
                                                       int width, int height);

    // ---- Skia path worker（guest Path.op/drawPath -> 宿主真 Skia）----
    public static native long nativeSkiaPathNextRequest();

    public static native byte[] nativeSkiaPathRequest(long id);

    public static native void nativeSkiaPathComplete(long id, byte[] response);

    /**
     * 宿主桥接值面：把系统服务真值快照（"k=v\n" 行编码，如 telephony.*）推入
     * VM；guest lib 类经 com.nestvm.runtime.Host.get(key) 读取（桥接优先口径）。
     */
    public static native void nativeSetHostValues(String encoded);

    /**
     * 宿主传感器桥：传感器描述表（每行 "type|name|vendor|version|maxRange|resolution|power|minDelay"）。
     * guest lib android.hardware.SensorManager 经 VmHostSensors.list() 读取。
     */
    public static native void nativeSensorSetList(String encoded);

    /** 宿主传感器桥：实时事件入 VM 队列（guest 主会话线程轮询派发）。 */
    public static native void nativeSensorPush(int type, float[] values, long timestamp);

    /**
     * 宿主通知桥：阻塞取一条 guest 通知请求（200ms 超时返回 null；小端线
     * 格式见 hostbridge/notification_bridge.h）。由 NotificationBridge 分发线程调用。
     */
    public static native byte[] nativeNotificationTake();

    /**
     * 宿主 Toast 桥：阻塞取一条 guest Toast 请求（200ms 超时返回 null；
     * 小端线格式见 hostbridge/toast_bridge.h）。由 ToastBridge 分发线程调用。
     */
    public static native byte[] nativeToastTake();
    public static native byte[] nativeUiTake();
    public static native void nativeUiApplied(int kind, boolean success);

    /**
     * 宿主弹层桥：阻塞取一条 guest PopupMenu 请求（200ms 超时返回 null；
     * 小端线格式见 hostbridge/popup_bridge.h）。由 PopupMenuBridge 分发线程调用。
     */
    public static native byte[] nativePopupTake();

    public static native byte[] nativeSqliteTake();

    public static native void nativeSqliteComplete(long id, byte[] response);

    /** 当前运行进度日志快照（VM/考卷线程写入；UI 轮询显示，线程安全）。 */
    public static native String nativeGetRunProgress();

    /** 清空进度日志（每次启动/跑卷前调用）。 */
    public static native void nativeClearRunProgress();

    /**
     * Creates an independent VM-owned application process.
     *
     * <p>hostContext 只作"借用能力"的锚点：宿主对象/宿主 API 需要真 Context 时
     * 才有得用。它不参与 guest 语义——guest 拿到的 Context 一律是 lib 的
     * ContextImpl/VmContext，绝不把宿主 Context 当 guest 的 Context。
     */
    public static native int nativeCreateAppProcess(
            android.content.Context hostContext, String runtimeDexPath, String apkPath);

    /** Runs one VM application process on the calling worker thread. */
    public static native String nativeRunAppProcess(
            int processId, String runtimeDexPath, String apkPath);

    /** Selects the foreground VM process used by the single host display. */
    public static native void nativeSetActiveAppProcess(int processId);

    public static native boolean nativeAppProcessIsRunning(int processId);

    public static native boolean nativeAppProcessSelfExited(int processId);

    public static native boolean nativeAppProcessRelaunchRequested(int processId);

    public static native void nativeStopAppProcess(int processId);

    /** 多会话后台驻留：协作挂起/恢复指定 AppProcess 的 guest 会话（保留 VM/UI 状态）。 */
    public static native void nativeSuspendAppProcess(int processId);

    public static native void nativeResumeAppProcess(int processId);

    public static native void nativeReleaseAppProcess(int processId);

    /**
     * 运行统计：[0]=ok, [1]=VM 堆已用字节, [2]=VM 堆上限字节,
     * [3]=CPU 占用（0.1% 单位，15 表示 1.5%）。进程不存在返回 [0]。
     */
    public static native long[] nativeGetAppProcessStats(int processId);

    public static native void nativeRequestAppProcessSnapshot(int processId);


    public static native void nativeSetAppProcessWindowSize(
            int processId, int width, int height);

    public static native byte[] nativePollAppProcessFrames(int processId);

    /**
     * 拉取会话帧队列：u32 count + 每帧 (u32 len + SCN1 字节)。
     * 无帧返回 null；宿主按序应用 full 基线和 ScenePatch。
     */
    public static native byte[] nativeSessionPollFrames();

    /**
     * AOSP starting window（首帧前预览层）：VM 按 launcher Activity 主题解析
     * android:windowBackground（activity theme 优先、app theme 兜底）。
     * 协议：u32 bgColor / u32 gravity / u32 bitmapLen / bitmap bytes（LE）；
     * 未就绪或无 windowBackground 返回 null。
     */
    public static native byte[] nativeGetStartingWindow();

    /**
     * 宿主 vsync 帧边界信号：frameTimeNanos 取 Choreographer 帧时间。Guest 帧
     * 循环把它当作帧边界（每边界至多出一帧），从而与显示刷新相位锁定。
     */
    public static native void nativeBeginFrame(int processId, long frameTimeNanos);

    /** 请求结束当前会话。 */
    public static native void nativeSessionStop();

    /** 会话是否存活（首帧后 active=true，结束/失败 false）。 */
    public static native boolean nativeSessionIsRunning();

    /** 调试：guest 方法入口 trace（类 descriptor 子串，逗号分隔；空串关闭）。 */
    public static native void nativeSetGuestTrace(String patterns);

    /** 会话窗口逻辑尺寸（启动前设置；宽度通常 720 = 360dp，高度按宿主内容区比例）。 */
    public static native void nativeSetGuestWindowSize(int width, int height);

    /**
     * 取最近的 SCN1 v12 Scene 帧。首帧为 full，后续通常是 patch；Host 由
     * SceneCodec/SceneStore/SceneView 消费。
     */
    public static native byte[] nativeGetViewSnapshot();

    /** 把宿主 native allocator 空闲页归还内核（后台线程调用，不能放在 guest 挂起路径）。 */
    public static native void nativePurgeHostAllocator();

    /**
     * 按句柄取整屏像素型 Drawable 规格（[kind=5][w][h][pixels]）。宿主只在首次
     * 见到 [kind=6][id] 时取一次并缓存；句柄未命中（从未下发/已淘汰）返回 null。
     */
    public static native byte[] nativeGetDrawableSpec(long id);
    public static native android.graphics.Bitmap nativeDecodeDrawableSpecBitmap(long id);

    /** 按句柄回取场景资源负载（整屏像素型资源不再每帧内嵌）。句柄已淘汰返回 null。 */
    public static native byte[] nativeGetSceneResourcePayload(long handle);

    /**
     * 直接把句柄型 raw ARGB 资源解码成 Bitmap（native 内部 swizzle 到 RGBA），
     * 避免把数 MB 的负载 + int[] 搬进 Java 堆触发 ART 大对象空间膨胀。
     * 句柄未命中/格式不合法返回 null。
     */
    public static native android.graphics.Bitmap nativeDecodeSceneResourceBitmap(long handle);

    /**
     * UI 桥接：按快照 handle.object_id 的点击回灌（推荐路径）。object_id 是
     * guest View 身份（与 mId 无关），无 id 的视图（mId==0）也能精确寻址。
     */
    public static native String nativeDispatchViewObjectClick(int objectId);
    public static native String nativeDispatchViewFocus(int objectId, boolean focused);
    public static native String nativeDispatchViewAdapter(int objectId, int position, long id);
    public static native String nativeDispatchViewAdapterSelection(int objectId, int position);

    /** 长按回灌：host 长按 -> objectId -> guest performLongClick/OnLongClickListener。 */
    public static native String nativeDispatchViewLongClick(int objectId);

    /** 文本输入回灌：host EditText 键入 -> objectId+文本 -> guest setText/TextWatcher。 */
    public static native String nativeDispatchViewText(int objectId, String text);

    /**
     * Raw touch transport. Guest owns hit-testing and dispatch; the host sends
     * the same action/pointer/time fields it received from MotionEvent.
     */
    public static native void nativeDispatchWebViewEvent(int objectId, int type,
            String url, String extra, String extra2, int progress);

    public static native void nativeDispatchTouch(int action, int pointerCount,
                                                  long downTime, long eventTime,
                                                  float[] xs, float[] ys, int[] pointerIds,
                                                  int metaState, int source, int flags);

    /** Transient Guest-computed overscroll: [objectId, x, y], or null. */
    public static native int[] nativeTakeOverscroll();

    public static native void nativeRegisterExternalSurface(
            int guestSurfaceId, android.view.Surface surface);

    public static native void nativeUnregisterExternalSurface(int guestSurfaceId);

    /** Raw key/gamepad transport; Guest focus decides the receiver. */
    public static native void nativeDispatchKeyEvent(int action, int keyCode, int repeatCount,
                                                     long downTime, long eventTime,
                                                     int metaState, int deviceId,
                                                     int scanCode, int source, int flags);

    /** Generic motion axes (joystick/gamepad/mouse); Guest decides the receiver. */
    public static native void nativeDispatchGenericMotion(int action, long downTime,
                                                          long eventTime, float[] axes,
                                                          int metaState, int source, int flags);

    /** IME commit/composition/selection event for one editable Scene node. */
    public static native void nativeDispatchImeText(int objectId, String text,
                                                    int selectionStart, int selectionEnd,
                                                    int eventKind);

    /** IME editor action (IME_ACTION_NEXT/DONE/SEARCH...). */
    public static native void nativeDispatchImeAction(int objectId, int actionId);

    /** Ask the live session for a full Scene baseline after a patch-range miss. */
    public static native void nativeRequestUiSnapshot();

    /** SeekBar 拖拽回灌：phase 0=progress / 1=startTracking / 2=stopTracking。 */
    public static native String nativeDispatchViewSeek(int objectId, int progress, int phase);

    /** RatingBar 拖星回灌：milliRating = rating * 1000。 */
    public static native String nativeDispatchViewRating(int objectId, int milliRating);

    /** Scrollable 回灌：宿主本地 viewport 手势/fling 结束 -> guest scrollTo(x,y)。 */
    public static native String nativeDispatchViewScroll(int objectId, int x, int y);

    /** DrawerLayout 开合回灌：host 手势开合 -> objectId+open -> guest DrawerListener。 */
    public static native String nativeDispatchViewDrawer(int objectId, boolean open);

    /** Toolbar 菜单项点击回灌：host 真 Toolbar 溢出菜单 -> objectId+index。 */
    public static native String nativeDispatchViewMenuClick(int objectId, int itemIndex);

    /** DatePicker/TimePicker 字段回灌：objectId + (a,b,c)（年月日 / 时分）。 */
    public static native String nativeDispatchViewFields(int objectId, int a, int b, int c);

    /**
     * 窗口类弹层回灌：token + kind（0 菜单项点击 / 1 外点关闭）+ index。
     * token 可指向 PopupWindow 或 Dialog（后者外点走 CancelDialogByToken）。
     * 由 PopupMenuBridge / InputRouter 物化层消费者调用。
     */
    public static native String nativeDispatchPopupEvent(int token, int kind, int index);

    /**
     * M3 加固考卷设备化：exam_smoke 同款引导 + LifecycleDriver 驱动 + 逐 phase/缺口
     * 诊断；System.loadLibrary 设备钩子接真 loader（APK 内 lib/&lt;abi&gt;/*.so 解压到
     * files/nativeLibDir -> dlopen -> JNI_OnLoad(VM JNIEnvExt) -> RegisterNatives 生效）。
     * 返回结构化报告：phase 序列、停点、缺口清单（分类+guest 栈）、native 库执行结果。
     */
    public static native String nativeRunExam(String runtimeDexPath, String apkPath);

    // ---- guest TLS -> 宿主 TLS 栈桥接（TlsBridge.java 消费；线格式见 core/tls_bridge.h）----

    /** 阻塞取一条 guest TLS 请求；返回 null = 桥接退出。 */
    public static native byte[] nativeTlsTake();

    /**
     * 投递 TLS 请求结果（宿主 TLS 线程调用）：
     * id = 请求 id；status = core/tls_bridge.h 状态；handle = OPEN 成功连接句柄；
     * data = 读数据/OPEN 元数据/错误诊断。
     */
    public static native void nativeTlsReply(long id, int status, long handle, byte[] data);
    public static native void nativeTlsReplySlice(long id, int status, long handle, byte[] data, int offset, int length);

    /**
     * 设备 TLS 桥接自检：引导 runtime.dex 并调用 guest
     * {@code com.nestvm.runtime.TlsSelfTest.run(host,443)}，走
     * TrustManagerFactory/SSLContext/createSocket(wrap) -> 宿主 TlsBridge 全链路。
     */
    public static native String nativeRunTlsSelfTest(String runtimeDexPath, String host);
}
