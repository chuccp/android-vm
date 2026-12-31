#pragma once

#include <array>
#include <deque>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <sys/types.h>
#include <utility>
#include <vector>

#include "nativevm/a64_cpu.h"
#include "nativevm/elf_image.h"
#include "nativevm/vm_address_space.h"
#include "nativevm/vm_heap_allocator.h"
#include "nativevm/native_types.h"
#include "nativevm/vm_signal.h"
#include "nativevm/vm_thread.h"
#include "nativevm/syscall_runtime.h"
#include "nativevm/fork_safe_mutex.h"

namespace nestvm::nativevm {

class DirectGuestAutoOptimizer;

bool HostGraphicsSymbolAvailable(const std::string &name);

struct NativeLoadResult {
  bool ok = false;
  std::string error;
  uint64_t initializer_steps = 0;
  uint64_t module_base = 0;
  uint32_t module_generation = 0;
  std::vector<std::string> dependencies;
};

struct NativeCallResult {
  bool ok = false;
  uint64_t value = 0;
  float float_value = 0.0f;
  double double_value = 0.0;
  uint64_t steps = 0;
  uint64_t first_pc = 0;
  uint64_t last_pc = 0;
  std::string error;
  A64CallTermination termination = A64CallTermination::kReturned;
};

class NativeRuntime {
  friend class DirectGuestAutoOptimizer;
 public:
  static bool CheckPendingBoundaryThunk(void* ctx, A64Cpu& cpu,
                                        std::string* error);

public:
  using GuestChildPidAllocator = uint32_t (*)(void *);

  NativeRuntime();
  NativeRuntime(const NativeRuntime &) = delete;
  NativeRuntime &operator=(const NativeRuntime &) = delete;
  ~NativeRuntime();

  NativeLoadResult Load(const std::vector<uint8_t> &elf,
                        const std::string &guest_path,
                        bool run_initializers = true,
                        bool exported_initializers_only = false,
                        bool allow_unresolved_symbols = false,
                        const std::string *host_image_path = nullptr,
                        bool defer_direct_registration = false);
  using GuestLibraryResolver =
      std::function<bool(const std::string &guest_path,
                         std::vector<uint8_t> *elf, std::string *error)>;
  NativeLoadResult LoadWithDependencies(const std::vector<uint8_t> &elf,
                                        const std::string &guest_path,
                                        GuestLibraryResolver resolver,
                                        bool run_initializers = true);
  NativeCallResult CallExport(const std::string &name,
                              const std::vector<uint64_t> &arguments);
  // 原生热点库直执行试点（用户态 ELF loader + 宿主 AArch64 ABI 直调）：
  // EnableDirectNativeModule 在模块重定位/初始化完成后把 PT_LOAD 页按
  // R/RX/RW 上权限并登记为可直执行；之后 CallExportDirect 直接以原生
  // 函数指针调用导出函数（x0-x7 整数参数，x0 返回值），不进入 JIT。
  // 仅适用于无 TLS 依赖、无外部调用、无栈保护的纯计算热点函数/库试点；
  // 普通 CallExport 路径保持不变。
  bool EnableDirectNativeModule(uint64_t module_base, std::string *error);
  NativeCallResult CallExportDirect(const std::string &name,
                                    const std::vector<uint64_t> &arguments);
  // 混合模式 per-function 白名单：模块已 EnableDirectNativeModule 后，把
  // guest 内部 bl/blr 跳转到该导出入口的调用改走原生直执行跳板（guest
  // GPR/FP/SP/TLS 由跳板切换，返回后继续原 JIT/解释路径）。需调用方保证
  // 目标函数不依赖外部 PLT/JNI/GL/syscall；未登记函数保持原路径。
  bool EnableDirectGuestFunction(uint64_t module_base,
                                 const std::string &name, std::string *error);
  // 细粒度按地址启用（用于静态分析选出的内部热点函数/任意入口，无需整库
  // 上 RX）：只快照目标所在 4KB 代码页为匿名 RX，然后登记 guest 直执行入口。
  bool EnableDirectGuestAddress(uint64_t address, std::string *error);
  // 批量登记多个已验证的 guest 直执行入口（跨模块 callee / guest PLT stub），
  // 只发布一次入口表快照，避免逐条拷贝 O(n²)。
  bool EnableDirectGuestAddresses(const std::vector<uint64_t> &addresses,
                                  std::string *error);
  // 只快照并设为 RX，不登记直执行入口（用于热点函数内部 callee 所在页；
  // 这些 callee 只能由已登记的直执行函数原生 bl 进入，不需要 JIT 分派）。
  bool EnableDirectGuestPage(uint64_t address, std::string *error);
  // 兼容加速：把 guest PLT stub（16 字节）改写成
  //   ldr x16, #8; br x16; .quad host_target
  // 并把该 PLT 地址登记为直执行入口；仅用于 memcpy/memset/memmove/strcmp
  // 等纯内存/字符串函数，host 与 guest 指针同 VA，不涉及 guest TLS/堆语义。
  bool EnableDirectGuestImport(uint64_t plt_address, void *host_target,
                               std::string *error);
  // 批量版本：一次快照/改写同一模块 PLT 页并只发布一次入口表，避免逐条
  // 登记产生 O(n²) 表拷贝和多次 mprotect/代码缓存失效。
  bool EnableDirectGuestImports(
      const std::vector<std::pair<uint64_t, void *>> &imports,
      std::string *error);
  // 通用 compat 导入：PLT stub -> 宿主 compat stub -> NestVmDirectCompatBridge
  // -> NativeRuntime::HandleExternal。imports 的 second 是完整 external token。
  // 桥接会保存 guest 参数/FP 状态，切回宿主 TLS，分派后把返回值写回 guest。
  bool EnableDirectGuestExternalImports(
      const std::vector<std::pair<uint64_t, uint64_t>> &imports,
      std::string *error);
  // 查询符号在当前运行时外部符号表中的函数 token（数据符号/未注册返回 false）。
  bool ResolveDirectGuestImportToken(const std::string &name,
                                     uint64_t *token);
  bool ReadGuestU64(uint64_t address, uint64_t *value) const;
  bool ReadGuestRange(uint64_t address, void *out, size_t size) const;
  bool WriteGuestU64(uint64_t address, uint64_t value);
  bool IsKnownExternalToken(uint64_t token) const;
  // 为外部 compat/JNI token 生成 guest 可执行 stub（guest PLT/JNI 函数表在
  // 直执行与 JIT 两种模式下都能进入兼容桥接通路）。按批分配新页并在注册到
  // 地址空间前一次性写入/置 RX，避免未写满页被二次 mprotect。
  bool EnsureExternalGuestStubs(const std::vector<uint64_t> &tokens,
                                std::vector<uint64_t> *stubs,
                                std::string *error);
  uint64_t EnsureExternalGuestStub(uint64_t token);
  // 整模块直执行：校验可执行段均为纯 RX 后把所有可执行页原子快照为可执行
  // 页并批量登记入口（函数起点/PLT stub）。调用方已完成安全指令扫描及数据
  // token 改写；失败时模块保持 JIT 路径不变。
  bool EnableDirectGuestModule(uint64_t module_base,
                               const std::vector<uint64_t> &entries,
                               std::string *error);
  // 为直执行 guest 代码自身调用 JIT-only 模块函数生成 host 侧 guest-call
  // stub（保存 guest 参数/栈，经 NestVmDirectGuestCallBridge 进入 JIT）。
  bool EnableDirectGuestCallImport(uint64_t plt_address, uint64_t guest_target,
                                   std::string *error);
  // 返回 guest_target 对应的 host 侧 guest-call stub（不存在则创建）；用于
  // 运行时把指向 JIT-only/加固模块的函数指针改写成可安全调用的入口。
  uint64_t EnsureDirectGuestCallStub(uint64_t guest_target);
  // 把进入直执行前改写过的 guest-call stub 还原成原始 guest 目标地址；
  // 不是 stub 时返回 0。用于 pthread_create 等把函数指针当数据传递的接口。
  uint64_t ResolveDirectGuestCallStub(uint64_t stub_address);
  void NoteNonDirectGuestModule(uint64_t module_base);
  bool IsNonDirectGuestCodePointer(uint64_t value) const;
  uint64_t RewriteDirectGuestCodePointer(uint64_t value);
  // 通用模块注册：任何 guest 原生库加载完成后调用，解析自身 ELF/PLT 并把
  // 纯内存字符串导入切到 host 实现；后续由热点采样自动提升安全函数。
  void RegisterDirectGuestModule(uint64_t module_base,
                                 const std::string &host_path);
  void UnregisterDirectGuestModule(uint64_t module_base);
  size_t DirectGuestFunctionCount() const;
  NativeCallResult CallAddress(uint64_t address,
                               const std::vector<uint64_t> &arguments);
  NativeCallResult CallInternal(uint64_t address,
                                const std::vector<uint64_t> &arguments);
  NativeCallResult CallInternal(uint64_t address,
                                const uint64_t *arguments, size_t count);
  NativeCallResult CallInternalAbi(uint64_t address,
                                   const uint64_t *gp, size_t gp_count,
                                   const uint64_t *fp, size_t fp_count,
                                   const uint64_t *stack, size_t stack_count);
  using GuestLibraryLoader =
      std::function<NativeLoadResult(const std::string &guest_path)>;
  // 仅取消本 NativeRuntime（单会话）的全部 guest 原生线程。
  void RequestSessionCancel() {
    if (threads_ != nullptr) threads_->RequestSessionCancel();
  }
  // Guest fork 子进程里只有当前线程存活；把可能被已消失线程持有的 VM 锁重置为未锁定态。
  void ResetMutexesAfterForkChild();
  void SetGuestLibraryLoader(GuestLibraryLoader loader) {
    guest_library_loader_ = std::move(loader);
  }
  void SetGuestLibraryResolver(GuestLibraryResolver resolver) {
    guest_library_resolver_ = std::move(resolver);
  }
  // 当前 OS 线程的 Java 线程身份提供者（由 JNI/运行时层安装）：native runtime
  // 激活晚于 Java 线程启动时，首次进入 guest native 代码前按需补齐 GuestThread。
  using CurrentJavaThreadProvider = bool (*)(void* ctx, uint64_t* peer,
                                             bool* is_main, const char** name);
  void SetCurrentJavaThreadProvider(CurrentJavaThreadProvider provider,
                                    void* ctx) {
    current_java_thread_provider_ = provider;
    current_java_thread_provider_ctx_ = ctx;
  }
  bool FindExport(const std::string &name, GuestSymbol *symbol) const;
  bool FindExportInModule(const std::string &name, uint32_t module_generation,
                          GuestSymbol *symbol) const;
  bool PrepareJniShell(std::string *error);
  NativeCallResult CallJniOnLoad();
  NativeCallResult CallJniOnLoadForModule(uint32_t module_generation);
  uint64_t RegisterExternalThunk(const std::string &logical_name);
  bool FindExternalSymbol(const std::string &name, uint64_t *token) const;
  bool RegisterExternalSymbolIfMissing(const std::string &name,
                                       uint64_t *token);
  bool ExternalNameForToken(uint64_t token, std::string *name) const;
  void SetExternalFallback(A64Cpu::ExternalCall fallback) {
    external_fallback_ = std::move(fallback);
  }
  GuestAddressSpace &address_space() { return address_space_; }
  void SetProcessIdentity(std::string package_name, std::string data_root,
                          uint32_t process_pid = 0,
                          uint32_t parent_process_pid = 0,
                          uint32_t process_uid = 0,
                          GuestChildPidAllocator child_pid_allocator = nullptr,
                          void *child_pid_allocator_ctx = nullptr,
                          std::string host_apk_path = {});
  uint64_t AllocateGuestMemory(size_t size, size_t alignment,
                               std::string *error) {
    return AllocateGuest(size, alignment, error);
  }
  void ReleaseGuestMemory(uint64_t address) {
    ReleaseGuestAllocation(address);
  }
  uint64_t guest_java_vm() const { return guest_java_vm_; }
  uint64_t guest_jni_env() const { return guest_jni_env_; }
  uint64_t CurrentGuestJniEnv() const;
  uint64_t AttachCurrentGuestThread();
  int DetachCurrentGuestThread();
  bool CurrentGuestThreadAttached() const;
  // Java OS 线程接入 guest native 执行上下文：每个 Java 线程一个 GuestThread
  // （main 复用 main_thread_），绑定在调用 OS 线程的 thread_local current 上。
  bool AttachJavaThread(uint64_t peer, bool is_main, const std::string& name,
                        std::string* error);
  bool BindCurrentJavaPeer(uint64_t peer);
  void DetachJavaThread();
  bool SetGuestPageSize(uint32_t page_size, std::string *error);
  bool SendProcessSignal(int signal_number);
  bool UnloadGuestModule(uint64_t module_base, std::string *error) {
    return UnloadGuestLibrary(module_base, error);
  }
  bool BindJavaThreadPeer(uint64_t pthread_identity, uint64_t peer,
                          std::string *error);
  uint64_t FindJavaThreadPeer(uint64_t pthread_identity) const;
  size_t loaded_module_count() const { return modules_.size(); }
  std::string FindModulePathAt(uint64_t address) const {
    for (const auto &module : modules_) {
      if (module == nullptr) continue;
      if (address >= module->base() &&
          address < module->base() + module->mapped_size()) {
        return module->guest_path();
      }
    }
    return std::string();
  }

  uint64_t FindModuleBaseAt(uint64_t address) const {
    for (const auto &module : modules_) {
      if (module == nullptr) continue;
      if (address >= module->base() &&
          address < module->base() + module->mapped_size()) {
        return module->base();
      }
    }
    return 0;
  }
  bool has_executable_guest_range() const {
    return address_space_.HasExecutableRange();
  }
  const ElfImage *image() const {
    return modules_.empty() ? nullptr : modules_.back().get();
  }
  const GuestAddressSpace &address_space() const { return address_space_; }
  GuestHeapAllocator &guest_heap() { return *guest_heap_; }
  const GuestHeapAllocator &guest_heap() const { return *guest_heap_; }

private:
  struct ExternalCallContext;
  bool HandleExternal(uint64_t token, A64Cpu &cpu, std::string *error);
  bool HandleGuestSyscall(A64Cpu &cpu, std::string *error);
  bool EnsureMainThread(std::string *error);
  bool EnsureCurrentJavaThreadAttached();
  bool InitializeGuestStdio(std::string *error);
  bool InitializeGuestTimeGlobals(std::string *error);
  bool InitializeGuestMediaFormatGlobals(std::string *error);
  bool ResolveIfuncs(ElfImage &image, std::string *error);
  bool ResolveTlsdesc(ElfImage &image, std::string *error);
  // Android/bionic 动态链接语义：解析新模块重定位时先查自身（由 ElfImage
  // 处理），再按 BFS 顺序查自身 DT_NEEDED 本地依赖组，最后查全局已加载
  // 模块（按加载先后，先加载者优先）与平台兼容符号。
  void CollectLocalDependencyModules(
      const std::vector<uint8_t> &elf,
      std::vector<const ElfImage *> *local_modules) const;
  uint64_t AllocateGuest(size_t size, size_t alignment, std::string *error);
  void ReleaseGuestAllocation(uint64_t address);
  uint64_t AllocateGuestString(const std::string &value, std::string *error);
  uint64_t ResolveDlopen(uint64_t path_address, int flags);
  uint64_t ProjectPlatformLibrary(const std::string& guest_path,
                                  uint64_t* exec_base_out);
  uint64_t ResolveDlsym(uint64_t handle, uint64_t name_address);
  int ResolveDlclose(uint64_t handle, A64Cpu &cpu, std::string *error);
  std::vector<uint64_t> DlopenModuleScope(uint64_t root_base) const;
  bool UnloadGuestLibrary(uint64_t module_base, std::string *error);
  int64_t ResolveDlIterate(uint64_t callback, uint64_t data, A64Cpu &cpu,
                           std::string *error);
  bool ResolveGuestRam(uint64_t address, uint64_t *begin, uint64_t *end) const;
  uint64_t GuestCStringLength(uint64_t address) const;
  bool RunThreadKeyDestructors(GuestThread &thread, A64Cpu &cpu,
                               std::string *error);
  bool RebuildGuestEnvironment(std::string *error);
  bool ProjectVirtualFile(const std::string &path, std::string *bytes) const;
  bool OpenVirtualFile(const std::string &path, int flags, uint64_t *handle);

  GuestAddressSpace address_space_;
  std::unique_ptr<GuestHeapAllocator> guest_heap_;
  // Android/bionic 动态链接器全局锁语义：ELF 装载、重定位、模块表与导出表
  // 更新必须串行；recursive 以允许 JNI_OnLoad/构造函数/回调内重入 dlopen。
  mutable ForkSafeRecursiveMutex module_mutex_;
  std::vector<std::unique_ptr<ElfImage>> modules_;
  // 全局导出表只存指向各 ElfImage::symbols_ 稳定节点的指针（unordered_map
  // 节点地址不随 rehash 失效；模块卸载时先 erase），避免每符号重复一份 24B
  // GuestSymbol（大型多库应用合计 ~10 万导出，省 ~1.5MB+缓存）。
  std::unordered_map<nestvm::runtime::VmString, const GuestSymbol*,
                     TransparentStringHash, std::equal_to<>>
      exports_;
  std::set<uint64_t> direct_guest_entries_;
  std::deque<std::vector<uint64_t>> direct_guest_tables_;
  std::unordered_map<uint64_t, void *> direct_external_stubs_;
  std::unordered_map<uint64_t, uint64_t> direct_guest_call_stubs_;
  std::unordered_map<uint64_t, uint64_t> direct_guest_stub_targets_;
  struct NonDirectCodeRange {
    uint64_t begin = 0;
    uint64_t end = 0;
  };
  std::deque<std::vector<NonDirectCodeRange>> non_direct_range_tables_;
  std::atomic<const std::vector<NonDirectCodeRange>*> non_direct_ranges_{
      nullptr};
  std::unordered_map<uint64_t, uint64_t> guest_external_stubs_;
  struct GuestExternalStubPage {
    uintptr_t base = 0;
    size_t size = 0;
    size_t used = 0;
  };
  std::vector<GuestExternalStubPage> guest_external_stub_pages_;
  std::mutex guest_external_stub_mutex_;
  const std::vector<uint64_t> *direct_guest_table_ = nullptr;
  std::unique_ptr<DirectGuestAutoOptimizer> direct_auto_optimizer_;
  std::unique_ptr<GuestThreadManager> threads_;
  std::unique_ptr<GuestSignalDispatcher> signals_;
  std::unique_ptr<GuestSyscallDispatcher> syscalls_;
  GuestThread *main_thread_ = nullptr;
  CurrentJavaThreadProvider current_java_thread_provider_ = nullptr;
  void *current_java_thread_provider_ctx_ = nullptr;
  std::map<std::string, uint64_t, std::less<>> external_symbols_;
  struct ExternalNameEntry {
    std::string name;
    std::atomic<uint8_t> route{0};
    // 热内存函数快速分派标记（SetExternalName 时算好）：绕开外部调用
    // 上下文构造与几十个字符串比较。0 表示走常规分派。
    uint8_t fast_op = 0;
    // 通用高频运行时符号的直通处理器编号：在外部调用入口第一跳就执行，
    // 绕过追踪、上下文构造和逐符号字符串比较；与具体 guest 程序无关。
    uint8_t fast_dispatch = 0;
    bool stack_chk = false;
  };
  std::unordered_map<uint64_t, ExternalNameEntry> external_names_;
  // 固定小数组替代原 0x40000(262144)*8=2MB 全量指针表：低区覆盖内建符号，
  // 高区覆盖 next_external_token_ 顺序分配的运行时 thunk（0x10001 起）。
  // 超出覆盖范围的 token 自动回落到 external_names_ 哈希表，行为不变；数组
  // 固定容量不重分配，加载期写入与 JIT 线程读取无 UAF/竞态窗口。
  static constexpr size_t kExternalFastLow = 8192;
  static constexpr size_t kExternalFastHigh = 16384;
  std::array<ExternalNameEntry*, kExternalFastLow> external_fast_low_{};
  std::array<ExternalNameEntry*, kExternalFastHigh> external_fast_high_{};
  void SetExternalName(uint64_t token, const std::string& name);
  // Guest Java threads can invoke guest native methods concurrently. All
  // top-level calls currently share main_thread_'s A64 context and stack, so
  // serialize access until per-thread native contexts exist.
  ForkSafeRecursiveMutex native_call_mutex_;
  std::mutex environment_mutex_;
  std::map<std::string, std::string> environment_;
  std::map<std::string, uint64_t, std::less<>> environment_strings_;
  uint64_t guest_environ_storage_ = 0;
  std::mutex allocation_mutex_;
  std::map<uint64_t, size_t> allocations_;
  uint64_t guest_stdio_globals_ = 0;
  uint64_t guest_time_globals_ = 0;
  uint64_t guest_mediaformat_globals_ = 0;
  struct GuestDirectoryState;
  std::map<uint64_t, std::unique_ptr<GuestDirectoryState>> guest_directories_;
  struct GuestFileState;
  std::mutex file_mutex_;
  std::map<uint64_t, std::unique_ptr<GuestFileState>> guest_files_;
  uint64_t next_file_handle_ = 0x100;
  std::map<uint64_t, uint64_t> path_strings_;
  std::map<std::string, uint64_t, std::less<>> dl_handles_;
  std::map<uint64_t, uint64_t> dl_handle_modules_;
  std::map<uint64_t, size_t> dl_handle_refs_;
  std::set<uint64_t> dl_owned_modules_;
  std::set<uint64_t> dl_global_modules_;
  std::set<uint64_t> dl_platform_handles_;
  std::map<std::string, uint64_t> platform_library_bases_;
  std::map<std::string, uint64_t> platform_library_exec_bases_;
  std::map<uint64_t, uint64_t> dl_phdr_infos_;
  std::map<uint64_t, GuestTlsdescRelocation> tlsdesc_entries_;
  std::map<uint64_t, std::vector<std::pair<uint64_t, uint64_t>>>
      cxa_finalizers_;
  GuestLibraryLoader guest_library_loader_;
  GuestLibraryResolver guest_library_resolver_;
  std::string process_package_name_;
  std::string process_data_root_;
  std::string process_host_apk_path_;
  uint32_t process_virtual_pid_ = 0;
  uint32_t process_virtual_parent_pid_ = 0;
  uint32_t process_virtual_uid_ = 0;
  uint32_t process_virtual_group_id_ = 0;
  uint32_t process_virtual_session_id_ = 0;
  uint32_t next_fork_pid_ = 20000;
  GuestChildPidAllocator child_pid_allocator_ = nullptr;
  void *child_pid_allocator_ctx_ = nullptr;
  std::mutex process_children_mutex_;
  std::map<uint32_t, pid_t> guest_to_host_child_pid_;
  std::map<pid_t, uint32_t> host_to_guest_child_pid_;
  std::map<uint32_t, uint32_t> guest_child_process_group_;
  std::map<uint32_t, uint32_t> guest_child_session_id_;
  std::mutex pthread_key_mutex_;
  std::map<uint32_t, uint64_t> pthread_key_destructors_;
  A64Cpu::ExternalCall external_fallback_;
  uint64_t next_external_token_ = 0;
  uint32_t next_module_generation_ = 1;
  uint32_t next_pthread_key_ = 0;
  uint64_t guest_java_vm_ = 0;
  bool forked_child_process_ = false;
#if defined(__ANDROID__)
  uint64_t crc_table_guest_ = 0;
#endif
  uint64_t guest_jni_env_ = 0;
  uint64_t next_dl_handle_ = 2;
  uint64_t dl_error_ = 0;
};

} // namespace nestvm::nativevm
