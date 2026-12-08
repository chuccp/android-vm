# Core Builtin 与 Runtime Lib 边界审计

> 审计日期：2026-12-08
>
> 范围：`app/src/main/cpp/core/framework_*.cc`、`builtins_*.cc` 与
> `runtime-libs/src/main/java`。
>
> 口径：本文所称 “lib” 指随 `runtime.dex` 打包的 Java 实现；“core builtin”
> 指由 C++ 注册类/方法并按 intrinsic 执行的实现。

## 1. 边界原则

应留在 core 的逻辑：

- Guest A64 执行、调度、safepoint、线程取消和 signal 恢复；
- syscall、FD、VFS 权限、路径投影和 Guest 内存；
- ELF、动态链接、JNI handle、native 调用桥；
- ZIP/ARSC/AXML/Surface/GL 等宿主字节或句柄 seam；
- 必须与宿主真实系统服务原子交互的操作。

应迁到 lib 的逻辑：

- 公开 Android 类、DTO、Builder、状态机中的纯 Java 部分；
- 集合、缓存、XML 文本处理、URI/Intent/DTO 组合；
- API 参数校验、异常时机、复制/快照/监听器分发；
- 不需要直接持有宿主 JNI 引用或 VM 对象指针的逻辑。

禁止的混合形态：

- C++ 手工复制一整套 Java 类状态机；
- lib 与 builtin 同时定义同一公开类；
- core 和 lib 各自维护一套排序、状态转换或缓存规则；
- 为宿主 seam 方便而把公开 API 整体留在 intrinsic。

## 2. 当前审计结果

| 模块 | 当前落位 | 主要问题 | 目标边界 | 优先级 |
| --- | --- | --- | --- | --- |
| XML / XmlPull | 已迁移到 lib | KXML parser/serializer、`XmlPullParser`、`XmlResourceParser`、`XmlBlock$Parser` 均由 runtime.dex 提供；core 仅解析 AXML 字节并写事件数组 | 保持当前结构 | 已完成 |
| View / ViewGroup / Widget | `framework_view.cc` 约 3.5k 行 builtin | measure/layout/focus/visibility/listener、View 属性存储和子节点规则大量属于 Java 状态机；core 同时承担 VM 对象操作与 UI bridge | Java 类迁入 `android.view`/`android.widget`；core 只保留 layout/presentation seam 和协议快照 | P0 |
| Handler / Looper / MessageQueue | `framework_os.cc` 约 2.3k 行 builtin | 消息池、队列排序、remove/has、Looper 状态和部分调度逻辑在 C++；与 GuestTask/协程边界耦合 | Message/Bundle DTO、队列比较和 public Handler API 迁 lib；core 保留阻塞唤醒、GuestTask 调度和 safepoint seam | P0 |
| Resources / Theme / TypedArray | `framework_resources_theme.cc` 约 2.1k 行 builtin | ARSC/AXML 字节解析与公开 API 包装、theme resolve、TypedArray 状态混在同一层 | ARSC/XML/drawable 字节解析留 core；`Resources`/`Theme`/`TypedArray` 的公开组合移到 lib，经窄 resource seam 访问 | P1 |
| ContentResolver / ContentProvider / Context storage | `framework_content_storage.cc` 约 1.5k 行 builtin | Provider 路由和 CRUD 需要 VM 对象交互，但 Uri builder、上下文目录命名和若干 DTO 规则是纯 Java | syscall/VFS 和 provider dispatch 留 core；Uri/file 逻辑与可选择的值对象迁 lib | P1 |
| GLES / EGL / WebView | `framework_builtins.cc` 内 builtin + 宿主调用 | 公开类注册、参数转换、host EGL/GLES 调用和状态查询集中在 registrar 文件 | public wrapper 与参数校验迁 lib；core 暴露 GL/WebView command bridge 与能力查询 | P1 |
| Connectivity / NetworkInfo / Wi-Fi DTO | `framework_net.cc` 约 builtin | 网络状态值对象、常量与宿主网络 seam 混合 | DTO、常量和转换逻辑迁 lib；host connectivity/DNS/TLS 留 seam | P1 |
| Notification / MediaSession | 已迁移到 lib | 值模型、Builder、同进程 session/controller 状态机已由 runtime.dex 提供 | 后续只补宿主通知/媒体系统桥 | 已完成基础 |
| Surface / TextureView | CPU Bitmap lib backend + bridge | UI 类与 surface/frame handoff 仍分属 builtin、协议和宿主 ViewFactory | 公共 surface 状态迁 lib；frame/fence/GL 句柄留 bridge | P2 |

## 3. 本轮已消除的边界问题

### XML

旧结构为：

- KXML parser/serializer 在外部 Java 库；
- `XmlPullParser`/`XmlResourceParser`/`XmlBlock$Parser` 却由 C++ builtin 注册；
- AXML intrinsic 与文本 XML lib 使用两套 parser 类型边界。

当前结构：

- KXML 由 `filteredBootLibrariesJar` 打入 runtime.dex；
- `XmlPullParser`、`XmlResourceParser`、`XmlBlock$Parser` 均为 runtime-libs；
- `XmlBlock$Parser` 完整实现 XmlPullParser + AttributeSet；
- C++ 只负责 AXML 字节解析、事件数组装配和资源 seam。

同时修复了 Gradle 缓存输入缺失：`filteredBootLibrariesJar` 现在显式依赖
`builtin_classes.def` 派生排除集，builtin/lib 迁移不会复用旧 jar。

### File.resolvePath

`File.resolvePath` 原先错误地对 `parent/child` 调用 `GuestPathToHost`。该方法是
纯 Java 路径组合，不应执行 VFS 投影；否则 `/tmp` 或租户路径会被二次映射。
当前已改为保持 Guest 可见路径，VFS 投影仅发生在实际文件系统 native 调用。

## 4. 推荐迁移顺序

1. Handler/MessageQueue：先迁纯 DTO、消息池、排序和 remove/has，保留
   GuestTask 唤醒/阻塞 seam。
2. View/Widget：先迁无宿主句柄的字段状态和 listener 分发，再迁 measure/layout；
   UI bridge 继续消费只读快照。
3. Resources/Theme/TypedArray：先定义 resource表查询 seam，再迁公开 API 和状态。
4. GLES/WebView：先固定 command/capability protocol，再迁 public wrappers。
5. Connectivity/Network DTO：最后迁移，避免与尚未闭环的网络行为同时改动。

每一步必须满足：

- 描述符、字段布局和公开签名保持兼容；
- core 对 lib 对象的访问改为命名 seam，禁止硬编码新布局；
- 删除对应 builtin 注册、intrinsic、manifest 项和 `api_stubs.inc` 重复桩；
- 运行对应宿主 smoke、ASAN、设备完成度、导入 APK 回归；
- 不能把“类已能加载”当作“行为已迁移”。

