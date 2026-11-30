// Runtime and target exam JNI entrypoints; included inside the contract TU.

// M3 考试入口：exam_smoke 同款引导 + LifecycleDriver + 逐 phase/缺口诊断 +
// System.loadLibrary 设备真 loader。返回结构化报告（恒非 null）。
jstring NativeRunExam(JNIEnv* env, jclass, jstring runtime_dex_path, jstring apk_path) {
  const char* boot_path = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* app_path = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  std::string report;

  using dexvm::framework::ConfigFromManifest;
  using dexvm::framework::LifecycleConfig;
  using dexvm::framework::LifecycleDriver;
  using dexvm::framework::PhaseRecord;
  using dexvm::runtime::ClassLinker;
  using dexvm::runtime::InternTable;
  using dexvm::runtime::VClass;
  using dexvm::runtime::VObject;
  using dexvm::runtime::VMState;

  do {
    if (boot_path == nullptr || app_path == nullptr) {
      report = "FAIL null path argument";
      break;
    }
    const std::string runtime_dex(boot_path);
    const std::string target_apk(app_path);
    const std::string native_lib_dir = DirName(target_apk) + "/nativeLibDir";

    // ---- 设备 loader 上下文（APK lib/<abi> 索引 + nativeLibDir）----
    ExamDeviceContext ctx;
    ctx.native_lib_dir = native_lib_dir;
    ::mkdir(native_lib_dir.c_str(), 0755);
    std::string so_err;
    bool so_index_ok = ctx.so_index.Build(target_apk, &so_err);

    // ---- 引导 VM（exam_smoke 同款：RegisterBuiltins + RegisterFrameworkBuiltins）----
    dexvm::mem::Heap heap;
    InternTable intern;
    ClassLinker linker(&heap, &intern);
    dexvm::runtime::RegisterBuiltins(&linker);
    dexvm::runtime::RegisterFrameworkBuiltins(&linker);
    VMState state;
    state.heap = &heap;
    state.intern = &intern;
    state.linker = &linker;
    // 自动 GC 接线（docs 12 章 22.10）：分配失败→GC 重试链 + OOM 预留单例
    dexvm::gc::GcAttach(state);
    dexvm::runtime::EnsureOomReserve(state);

    // guest JNI 面（InitJNIEnvExt：VMState->JNIEnvExt 登记 + native 派发钩子）
    dexvm::jni::JavaVMExt vm;
    dexvm::jni::InitJavaVMExt(&vm);
    dexvm::jni::JNIEnvExt jni_env;
    dexvm::jni::InitJNIEnvExt(&jni_env, &vm, &state);
    InstallJniTrace(&jni_env);  // JNI 面包屑（诊断；缺口归因用）

    std::string err;
    std::vector<std::unique_ptr<dexvm::session::Session>> sessions;
    std::vector<std::unique_ptr<dexvm::dex::DexFile>> owned_dex;

    // boot classpath：runtime.dex
    {
      auto boot = dexvm::session::Session::Open(runtime_dex, &err);
      if (boot == nullptr || boot->dex_blobs().empty()) {
        report = "FAIL: open runtime.dex: " + err;
        break;
      }
      for (const auto& blob : boot->dex_blobs()) {
        std::string derr;
        auto dex_file = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &derr);
        if (dex_file == nullptr) {
          report = "FAIL: parse boot dex " + blob.name + ": " + derr;
          break;
        }
        linker.AddBootDexFile(dex_file.get());
        owned_dex.push_back(std::move(dex_file));
      }
      if (!report.empty()) break;
      sessions.push_back(std::move(boot));
    }

    // 考卷 APK：app loader（18 dex / 梆梆伪加固）
    auto app_session = dexvm::session::Session::Open(target_apk, &err);
    if (app_session == nullptr || app_session->dex_blobs().empty()) {
      report = "FAIL: open target APK: " + err;
      break;
    }
    for (const auto& blob : app_session->dex_blobs()) {
      std::string derr;
      auto dex_file = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &derr);
      if (dex_file == nullptr) {
        report = "FAIL: parse app dex " + blob.name + ": " + derr;
        break;
      }
      linker.AddAppDexFile(dex_file.get());
      owned_dex.push_back(std::move(dex_file));
    }
    if (report.rfind("FAIL", 0) == 0) break;
    sessions.push_back(std::move(app_session));

    VObject* app_loader = nullptr;
    {
      VClass* cl = linker.FindClass("Ljava/lang/ClassLoader;");
      app_loader = cl != nullptr ? linker.AllocObject(cl) : nullptr;
      if (app_loader == nullptr) {
        report = "FAIL: app loader alloc";
        break;
      }
      linker.loaders().BindObject(app_loader, linker.loaders().default_app());
      // M5 资源面：APK zip 为 app loader 资源源（META-INF/services 等 entry）
      linker.loaders().default_app()->resource_zips.push_back(target_apk);
    }

    // ---- System.loadLibrary 设备钩子（真 loader；exam 结束解除）----
    ctx.vm = &vm;
    ctx.env = &jni_env;
    ctx.state = &state;
    ctx.app_loader = app_loader;
    g_exam = &ctx;
    dexvm::runtime::SetLibraryLoadHook(DeviceLibraryLoader);

    ProgressClear();
    ProgressAppend("target: " + target_apk);
    ProgressAppend("boot: " + runtime_dex);
    // ---- Manifest（考卷身份核对 = 测试数据断言，非壳适配）----
    const dexvm::session::ManifestInfo& mi = sessions.back()->manifest();
    LifecycleConfig cfg = ConfigFromManifest(mi);
    bool identity_ok = cfg.application_class == "com.zhihu.android.app.ZhihuApplication";

    // ---- VM 语义面补全（标准 Android framework API + 虚拟身份，报告记录）----
    std::vector<std::string> sem_added;
    std::vector<Probe> probes;

    // ---- LifecycleDriver 驱动 + 逐 phase 记录 ----
    std::vector<PhaseRecord> records;
    std::vector<std::vector<std::string>> stack_at_failure;
    LifecycleDriver driver(state, app_loader);
    driver.set_observer([&](const std::string& phase, bool begin, const PhaseRecord* rec) {
      if (begin) {
        // messagePump 的 begin 在 PumpLooperQueues 失败后才到达（泵先行、失败
        // 才补记录）——此时 last_throw_backtrace 已是泵内抛出栈，清空会丢诊断；
        // 其余 phase 正常清空隔离。
        if (phase != "messagePump") state.last_throw_backtrace.clear();
        return;
      }
      if (rec == nullptr) return;
      records.push_back(*rec);
      if (!rec->ok) {
        stack_at_failure.push_back(state.last_throw_backtrace);
        ProgressAppend("phase " + phase + " FAIL: " + rec->error);
      } else {
        stack_at_failure.push_back({});
        ProgressAppend("phase " + phase + " ok (" + std::to_string(rec->elapsed_ms) + " ms)");
      }
    });
    // ProviderInfo 预装配/注册诊断实时汇（FileProvider resolveContentProvider 面）
    driver.set_diagnostic_sink(
        [](const std::string& line) { ProgressAppend("preg " + line); });
    // M4.3：guest 执行期 native 崩溃护栏（解释器 SIGSEGV/栈溢出等 -> 可观测
    // 停点，报告照常产出；VM 自身 bug 如实记录为 vm-crash 缺口，不吞）。
    // 覆盖 semface/探针/生命周期链全部 guest 执行面。
    bool ran = false;
    bool vm_crash = false;
    bool vm_signal_crash = false;
    std::string vm_crash_detail;
    std::vector<std::string> crash_frames;  // 崩溃瞬间帧链（innermost 先）
    std::string crash_frame_shape;          // 重复同帧 = 语义死循环；深链独帧 = 语义套娃
    {
      // M4.4：GuestTask 1:1 线程模型（docs 04 章 14.2）——guest 执行整体以
      // main GuestTask 进协程调度器（Thread.start/join、Object.wait 的协程
      // wait/wake 要求 guest 执行处于 guest task 上下文）。
      dexvm::runtime::SetGuestSchedOps(dexvm::runtime::VmSchedBackendOps());
      // 设备考 guest 全程预算放大（默认 60s 只救死锁；SecNeo 解密/业务链深跑
      // 数分钟，60s 命中 = mid-flight 放弃、被误报 "unknown signal"——见
      // GuestRunFailureReason 归因）。30min 仍是 hang 安全网。
      dexvm::runtime::SetGuestRunBudgetMs(30ll * 60 * 1000);
      CrashGuard guard;
      bool ok = guard.Run(
          [&](std::string* e) {
            (void)e;
            return dexvm::runtime::RunGuestMain(state, [&](dexvm::runtime::VMState&) -> bool {
              semface::Complete(state, &linker, mi, target_apk, DirName(target_apk),
                                native_lib_dir, &sem_added);
              RunFaceProbes(state, linker, &probes);
              ran = driver.Run(cfg);
              // 考卷链驱动完成即收卷（guest 进程退出策略，builtins.h
              // GuestSchedOps.request_stop 语义）：调度器残留 guest 线程（juc
              // 线程池常驻 worker）不再把 run_main 拖到 30min 预算——链完成即
              // 产出报告（预算仍兜底中途 hang）。
              if (const dexvm::runtime::GuestSchedOps* sched =
                      dexvm::runtime::GuestSched()) {
                sched->request_stop();
              }
              return true;
            });
          },
          &vm_crash_detail);
      if (!ok) {
        // 崩溃瞬间帧链快照（形态归因：重复同帧 = 语义死循环/终止条件失效；
        // 深链独帧 = 语义套娃/人工递归）。siglongjmp 跳出 run_main，fiber 栈
        // 未回收（调度器随 longjmp 弃置、栈仍映射），frame 指针可读；必须在
        // GuestRuntimeReset 清表前快照。
        const std::vector<dexvm::runtime::Frame*>& fs = state.frame_stack;
        std::map<std::string, int> freq;
        size_t depth = fs.size();
        for (size_t i = depth; i > 0 && depth - i < 48; i--) {
          const dexvm::runtime::Frame* f = fs[i - 1];
          std::string s = "<unknown frame>";
          if (f != nullptr && f->method != nullptr) {
            s = (f->method->declaring != nullptr ? f->method->declaring->descriptor : "?") +
                "." + f->method->name + " (dex_pc=" + std::to_string(f->dex_pc) + ")";
          }
          crash_frames.push_back(s);
          std::string key = f != nullptr && f->method != nullptr ? f->method->name : "?";
          freq[key]++;
        }
        std::string top;
        int top_n = 0;
        for (const auto& [name, n] : freq) {
          if (n > top_n) {
            top_n = n;
            top = name;
          }
        }
        crash_frame_shape = "guest frame depth=" + std::to_string(depth) +
                            ", distinct methods=" + std::to_string(freq.size()) +
                            ", most repeated=" + top + " x" + std::to_string(top_n) +
                            (top_n >= 8 ? " (semantic loop suspect)" : "") +
                            (depth >= 8 && top_n < 8 ? " (nesting/套娃 suspect)" : "");
      }
      // vm-crash（siglongjmp 跳出 run_main）后 guest task 句柄失效：复位防再入
      dexvm::runtime::GuestRuntimeReset(&state);
      if (!ok) {
        vm_crash = true;
        // 归因分流（"unknown signal" 误报修正）：CrashGuard 的 error 只在信号
        // 路径写入（"guest native crash: SEGV_ACCERR @ 0x…"）；空 = 非信号失败
        // （调度器预算中止/未进入），走 GuestRunFailureReason，不再冒充信号崩溃。
        vm_signal_crash = vm_crash_detail.rfind("guest native crash", 0) == 0;
        if (vm_crash_detail.empty()) {
          const char* reason = dexvm::runtime::GuestRunFailureReason();
          vm_crash_detail = std::string("guest execution failed without signal (") +
                            (reason != nullptr && reason[0] != 0 ? reason
                                                                : "RunGuestMain returned false") +
                            ")";
        }
      }
    }
    if (vm_crash) {
      PhaseRecord crash_rec;
      crash_rec.name = vm_signal_crash ? "(vm-crash)" : "(guest-run-aborted)";
      crash_rec.ok = false;
      crash_rec.error = vm_crash_detail + " during guest execution (interpreter)";
      records.push_back(crash_rec);
      stack_at_failure.push_back({});
    }

    // ---- ExceptionInInitializerError 根因 post-mortem ----
    // <clinit> 失败被 EnsureClassInitialized 包装（内层异常被遮蔽）：对失败类的
    // <clinit> 直调复跑取内层异常与抛出栈（诊断面；失败 clinit 通常在首个缺口即
    // 抛，复跑副作用可忽略）。root_cause[record 下标] = {内层诊断, 内层栈}。
    std::map<size_t, std::pair<std::string, std::vector<std::string>>> root_cause;
    if (!vm_crash) {  // vm-crash 后解释器状态不可信，不做 clinit 复跑
    for (size_t i = 0; i < records.size(); i++) {
      if (records[i].ok) continue;
      const std::string& e = records[i].error;
      size_t p = e.find("ExceptionInInitializerError;: ");
      if (p == std::string::npos) continue;
      size_t q = e.find(" <clinit> failed", p);
      if (q == std::string::npos) continue;
      std::string desc =
          e.substr(p + std::strlen("ExceptionInInitializerError;: "), q - p -
               std::strlen("ExceptionInInitializerError;: "));
      VClass* k = linker.FindClass(desc);
      dexvm::runtime::VMethod* clinit = nullptr;
      if (k != nullptr) {
        for (auto& m : k->direct_methods) {
          if (m.name == "<clinit>") {
            clinit = &m;
            break;
          }
        }
      }
      if (clinit == nullptr) continue;
      state.last_throw_backtrace.clear();
      dexvm::runtime::Value rv{};
      // 复跑同样经 guest main fiber（M4.4）：深 clinit 链递归按 4MB fiber 栈
      // 承载，不压 1MB ART 线程栈（溢出根因修复）。
      bool replay_ok = true;
      dexvm::runtime::RunGuestMain(state, [&](dexvm::runtime::VMState& s) -> bool {
        replay_ok = dexvm::runtime::InvokeMethod(s, clinit, nullptr, 0, &rv);
        if (const dexvm::runtime::GuestSchedOps* sched = dexvm::runtime::GuestSched()) {
          sched->request_stop();
        }
        return true;
      });
      dexvm::runtime::GuestRuntimeReset(&state);
      if (!replay_ok && state.HasPendingException()) {
        dexvm::runtime::ObjHeader* ex = state.pending_exception;
        std::string idesc =
            ex != nullptr && ex->klass != nullptr ? ex->klass->descriptor : "Ljava/lang/Throwable;";
        std::string imsg;
        if (ex != nullptr && ex->klass != nullptr) {
          VObject* eo = reinterpret_cast<VObject*>(ex);
          for (VClass* kk = eo->klass; kk != nullptr && imsg.empty(); kk = kk->super_class) {
            for (const auto& f : kk->instance_fields) {
              if (f.name == "detailMessage") {
                dexvm::runtime::ObjHeader* s = nullptr;
                std::memcpy(&s, eo->field_data() + f.offset, sizeof(s));
                if (s != nullptr) {
                  imsg = static_cast<dexvm::runtime::VString*>(s)->ToModifiedUtf8();
                }
                break;
              }
            }
          }
        }
        state.ClearException();
        root_cause[i] = {idesc + ": " + imsg, state.last_throw_backtrace};
      } else {
        state.ClearException();
      }
    }
    }  // if (!vm_crash)

    // ---- 缺口收集（内层根因优先归类；包装异常记录于 diagnosis）----
    std::vector<Gap> gaps;
    for (size_t i = 0; i < records.size(); i++) {
      if (records[i].ok) continue;
      auto it = root_cause.find(i);
      if (it != root_cause.end()) {
        std::vector<Gap> g = ClassifyFailure(records[i].name, it->second.first,
                                             it->second.second);
        for (Gap& gap : g) {
          gap.diagnosis = it->second.first + " (wrapped: " + FirstLine(records[i].error, 160) + ")";
        }
        gaps.insert(gaps.end(), g.begin(), g.end());
      } else {
        std::vector<Gap> g = ClassifyFailure(records[i].name, records[i].error,
                                             stack_at_failure[i]);
        gaps.insert(gaps.end(), g.begin(), g.end());
      }
    }

    // loadLibrary 段：全部尝试均成功（至少一次尝试）
    const std::vector<LibLoadRecord>& loads = ctx.log;
    for (const LibLoadRecord& l : loads) {
      ProgressAppend("loadLibrary " + l.name + (l.ok ? " ok" : " FAIL") + " " + l.detail);
    }
    size_t loads_ok = 0;
    for (const auto& l : loads) {
      if (l.ok) loads_ok++;
    }
    bool loadlib_ok = !loads.empty() && loads_ok == loads.size();

    // 断言底线（M3 设备端）：通过 loadLibrary 段 / 进入 application.attachBaseContext /
    // 唯一卡点为明确记录的宿主特权·环境边界。
    bool entered_attach = false;
    for (const auto& r : records) {
      if (r.name == "application.attachBaseContext") entered_attach = true;
    }
    bool native_boundary_only = !entered_attach && !records.empty() && !records.back().ok;
    if (native_boundary_only) {
      std::vector<Gap> blocking = ClassifyFailure(records.back().name, records.back().error, {});
      for (const Gap& g : blocking) {
        if (g.type != GapType::kNativeLib) native_boundary_only = false;
      }
    }
    bool bottom_ok = entered_attach || loadlib_ok || native_boundary_only;

    const char* verdict = "FAIL";
    if (vm_crash) {
      verdict = vm_signal_crash ? "FAIL (vm-crash)" : "FAIL (guest-run-aborted)";
    } else if (identity_ok) {
      if (entered_attach) verdict = "PASS (attachBaseContext)";
      else if (loadlib_ok) verdict = "PASS (loadlib)";
      else if (native_boundary_only) verdict = "PASS (env-boundary)";
    } else {
      verdict = "FAIL (identity)";
    }

    // ---- 结构化缺口报告 ----
    AppendFmt(&report, "== zhihu exam report (M3 设备化 语义保真验证) ==\n");
    AppendFmt(&report, "target: %s\n", target_apk.c_str());
    AppendFmt(&report, "boot: %s (builtin classes after boot: %zu)\n", runtime_dex.c_str(),
              linker.all_classes().size());
    AppendFmt(&report, "nativeLibDir: %s\n", native_lib_dir.c_str());
    if (so_index_ok) {
      AppendFmt(&report, "apk native libs: %zu entries (%s), %.1f MB, other-abi %d\n",
                ctx.so_index.entries().size(), kAbiDir,
                static_cast<double>(ctx.so_index.abi_total_bytes()) / 1024.0 / 1024.0,
                ctx.so_index.other_abi_count());
    } else {
      AppendFmt(&report, "apk native libs: index FAILED: %s\n", so_err.c_str());
    }
    AppendFmt(&report, "manifest: package=%s application=%s launcher=%s providers=%zu\n",
              mi.package_name.c_str(), cfg.application_class.c_str(),
              cfg.activity_class.c_str(), cfg.providers.size());
    AppendFmt(&report, "identity check: %s\n", identity_ok ? "ok" : "MISMATCH");

    AppendFmt(&report, "\n-- semantic face probes (%zu) --\n", probes.size());
    for (const Probe& p : probes) {
      AppendFmt(&report, "  %s %-40s %s\n", p.ok ? "ok  " : "FAIL", p.name.c_str(),
                p.detail.c_str());
    }

    AppendFmt(&report, "\n-- vm semantic face completion (M3 exam boot, %zu items) --\n",
              sem_added.size());
    for (const std::string& s : sem_added) {
      AppendFmt(&report, "  + %s\n", s.c_str());
    }

    // ProviderInfo 预装配/attach 注册诊断（FileProvider resolveContentProvider 面）
    {
      const auto& regs = driver.provider_registration();
      AppendFmt(&report, "\n-- provider registration (%zu) --\n", regs.size());
      for (const std::string& s : regs) {
        AppendFmt(&report, "  %s\n", s.c_str());
        ProgressAppend("preg " + s);
      }
    }

    AppendFmt(&report, "\n-- native library execution (%zu loads, %zu ok) --\n", loads.size(),
              loads_ok);
    for (size_t i = 0; i < loads.size(); i++) {
      const LibLoadRecord& l = loads[i];
      AppendFmt(&report, "  [%zu] %s -> %s\n", i + 1, l.name.c_str(), l.path.c_str());
      if (!l.extract.empty()) AppendFmt(&report, "      %s\n", l.extract.c_str());
      AppendFmt(&report, "      %s %s\n", l.ok ? "ok  " : "FAIL", l.detail.c_str());
    }

    // RegisterNatives 生效证据：JNI_OnLoad 登记的 native 方法清单
    {
      std::vector<std::string> natives;
      for (dexvm::runtime::VClass* k : linker.all_classes()) {
        for (const auto& m : k->direct_methods) {
          if (m.jni_native_fn != nullptr) {
            natives.push_back(k->descriptor + "." + m.name + m.shorty + " (direct)");
          }
        }
        for (const auto& m : k->virtual_methods) {
          if (m.jni_native_fn != nullptr) {
            natives.push_back(k->descriptor + "." + m.name + m.shorty + " (virtual)");
          }
        }
      }
      AppendFmt(&report, "\n-- registered native methods (%zu, RegisterNatives) --\n",
                natives.size());
      for (const std::string& s : natives) {
        AppendFmt(&report, "  %s\n", s.c_str());
      }
    }

    // JNI 面包屑尾部（诊断：guest native 崩溃前的 FindClass/Get*ID/字段链）
    {
      const std::vector<std::string>& tr = ctx.jni_trace;
      size_t show = tr.size() > 40 ? 40 : tr.size();
      AppendFmt(&report, "\n-- jni trace (last %zu of %zu in ring; %zu total) --\n", show, tr.size(),
                ctx.jni_trace_calls);
      for (size_t i = tr.size() - show; i < tr.size(); i++) {
        AppendFmt(&report, "  %s\n", tr[i].c_str());
      }
    }

    AppendFmt(&report, "\n-- phase sequence (%zu, chain %s) --\n", records.size(),
              ran ? "completed" : "fail-stop");
    for (size_t i = 0; i < records.size(); i++) {
      AppendFmt(&report, "  [%zu] %-32s %s %lldms\n", i + 1, records[i].name.c_str(),
                records[i].ok ? "ok  " : "FAIL",
                static_cast<long long>(records[i].elapsed_ms));
      if (!records[i].ok) {
        AppendFmt(&report, "        diagnosis: %s\n",
                  FirstLine(records[i].error, 400).c_str());
      }
    }
    AppendFmt(&report, "stop point: %s\n",
              records.empty() ? "(none)" : records.back().name.c_str());
    if (!records.empty() && !records.back().ok) {
      AppendFmt(&report, "stop diagnosis: %s\n", records.back().error.c_str());
    }
    if (!crash_frames.empty()) {
      // 崩溃帧链形态（归因：同帧重复 = 语义死循环；深链独帧 = 语义套娃）
      AppendFmt(&report, "\n-- crash frame chain (%zu innermost of %s) --\n", crash_frames.size(),
                crash_frame_shape.c_str());
      for (const std::string& f : crash_frames) {
        AppendFmt(&report, "  at %s\n", f.c_str());
      }
    }

    AppendFmt(&report, "\n-- gap list (%zu entries) --\n", gaps.size());
    for (size_t i = 0; i < gaps.size(); i++) {
      const Gap& g = gaps[i];
      AppendFmt(&report, "  #%zu [%s] %s\n", i + 1, GapTypeName(g.type), g.target.c_str());
      AppendFmt(&report, "      caller: %s\n", g.caller.c_str());
      AppendFmt(&report, "      diagnosis: %s\n", g.diagnosis.c_str());
      for (size_t f = 0; f < g.stack.size() && f < 12; f++) {
        AppendFmt(&report, "        at %s\n", g.stack[f].c_str());
      }
      AppendFmt(&report, "      fix: %s\n", g.fix.c_str());
    }
    // 分类统计（unique target）
    std::map<std::string, int> by_type;
    std::map<std::string, int> unique;
    for (const Gap& g : gaps) {
      by_type[GapTypeName(g.type)]++;
      unique[std::string(GapTypeName(g.type)) + " " + g.target]++;
    }
    AppendFmt(&report, "\n-- gap summary --\n");
    for (const auto& [k, v] : by_type) {
      AppendFmt(&report, "  %-22s %d\n", k.c_str(), v);
    }
    AppendFmt(&report, "  unique (type,target)   %zu\n", unique.size());

    AppendFmt(&report, "\n-- bottom line --\n");
    if (vm_crash) {
      AppendFmt(&report, "%s (%s)\n",
                vm_signal_crash ? "vm native crash: YES" : "guest run aborted (no signal)",
                vm_crash_detail.c_str());
    }
    // 堆水位 + 自动 GC 观测（docs 12 章 22.10 AllocateInternalWithGc 重试链）：
    // gc 轮数/累计回收/重试链救回次数。裸兜底异常诊断面：klass==null 兜底 =
    // 异常类缺失或堆分配失败；used≈capacity 即 OOM 归因（自动 GC 耗尽 =
    // 存活集超容量）。
    AppendFmt(&report, "heap: %.1f MB used / %zu MB cap, live %zu, gc %zu runs (%.1f MB freed, %zu alloc recovered)\n",
              heap.bytes_allocated() / (1024.0 * 1024.0), heap.capacity() / (1024 * 1024),
              heap.live_count(), heap.gc_runs(), heap.gc_freed_bytes() / (1024.0 * 1024.0),
              heap.alloc_recovered());
    AppendFmt(&report, "loadLibrary segment passed: %s (%zu loads, %zu ok)\n",
              loadlib_ok ? "YES" : "NO", loads.size(), loads_ok);
    AppendFmt(&report, "entered application.attachBaseContext: %s\n",
              entered_attach ? "YES" : "NO");
    if (!entered_attach && native_boundary_only) {
      AppendFmt(&report,
                "blocked at native boundary: environment/privilege limitation "
                "(docs 29.2)\n");
    }
    AppendFmt(&report, "last phase: %s\n",
              records.empty() ? "(none)" : records.back().name.c_str());
    AppendFmt(&report, "RESULT: %s\n", verdict);
    (void)bottom_ok;

    // 解除设备钩子（上下文随本调用销毁）
    dexvm::runtime::SetLibraryLoadHook(nullptr);
    g_exam = nullptr;
  } while (false);

  if (boot_path != nullptr) env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
  if (app_path != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
  return env->functions->NewStringUTF(env, report.c_str());
}

// =====================================================================
// target-app 考卷 8 轮编排（nativeRunTargetExam）：
// tests/target_exam_table.h 哨兵契约表（R1-R6/R8 表驱动）+ R4 直跑线任务
// （File/Io/Monitor/Socket/Http panel 断言）+ R6 生命周期链/PM/Bundle-Intent
// 计分面 + R7 桥接出画断言（ViewSnapshot revision/首帧标记/guest 文本）。
// R8 = 真实 app 路径：guest System.loadLibrary（target-app
// HardenedNativeLoader static 块）-> VM LoadLibraryCommon -> 设备
// LibraryLoadHook -> APK lib/<abi> 提取 -> dlopen（fixture DT_NEEDED 带依赖
// payload）-> JNI_OnLoad（构造 cookie/TracerPid/dladdr/版本协商）->
// register() RegisterNatives a-g -> Java 侧哨兵断言（581-587）。
// 报告：逐轮 [Rn] PASS/FAIL 行（tools/target_exam_tests.sh logcat 解析）。
// =====================================================================

using dexvm::runtime::ClassLinker;
using dexvm::runtime::InvokeMethod;
using dexvm::runtime::ObjHeader;
using dexvm::runtime::Value;
using dexvm::runtime::VClass;
using dexvm::runtime::VMethod;
using dexvm::runtime::VMState;
using dexvm::runtime::VObject;
using dexvm::runtime::VString;

// 实例字段按名取（超类链回溯；RuntimePanel.label 等私有字段不设障——VM 视角
// 只有字段表，无 Java 访问控制语义）。
VObject* ExamFieldRef(VObject* o, const char* name) {
  if (o == nullptr || o->klass == nullptr) return nullptr;
  for (VClass* k = o->klass; k != nullptr; k = k->super_class) {
    for (const auto& f : k->instance_fields) {
      if (f.name == name) {
        ObjHeader* v = nullptr;
        std::memcpy(&v, o->field_data() + f.offset, sizeof(v));
        return static_cast<VObject*>(v);
      }
    }
  }
  return nullptr;
}

std::string ExamFieldString(VObject* o, const char* name) {
  ObjHeader* s = ExamFieldRef(o, name);
  return s != nullptr ? static_cast<VString*>(s)->ToModifiedUtf8() : std::string();
}

VString* ExamStr(ClassLinker* linker, const std::string& s) {
  std::u16string u16(s.begin(), s.end());
  return linker->AllocString(u16);
}

// 通用调用（self 显式；实例方法自动前置 self；失败 diag = 异常链）。
bool ExamInvoke(VMState& state, ClassLinker* linker, VObject* app_loader, const char* owner,
                const char* method, std::vector<std::string> params, const char* ret,
                bool is_static, VObject* self, const Value* args, size_t argc, Value* out,
                std::string* diag) {
  VClass* k = linker->FindClass(&state, app_loader, owner);
  if (k == nullptr) {
    *diag = "class not found: " + std::string(owner);
    return false;
  }
  if (!linker->InitializeClass(k, &state)) {
    *diag = "clinit failed: " + DescribeGuestException(state.pending_exception);
    state.ClearException();
    return false;
  }
  VMethod* m = nullptr;
  for (auto* list : {&k->direct_methods, &k->virtual_methods}) {
    for (auto& mm : *list) {
      if (mm.name == method && mm.IsStatic() == is_static && mm.param_types == params &&
          mm.return_type == ret) {
        m = &mm;
        break;
      }
    }
    if (m != nullptr) break;
  }
  if (m == nullptr) {
    *diag = "method not found: " + std::string(owner) + "." + method;
    return false;
  }
  Value argv[8];
  size_t n = 0;
  if (!is_static) argv[n++].ref = self;
  for (size_t i = 0; i < argc && n < 8; i++) argv[n++] = args[i];
  if (!InvokeMethod(state, m, n > 0 ? argv : nullptr, n, out)) {
    *diag = DescribeGuestException(state.pending_exception);
    state.ClearException();
    return false;
  }
  return true;
}

// 表驱动探针（self 构造 + int 形参；返回哨兵 int）。
bool ExamTableProbe(VMState& state, ClassLinker* linker, VObject* app_loader,
                    const dexvm::tests::TargetExamProbe& p, int32_t* got, std::string* diag) {
  VClass* k = linker->FindClass(&state, app_loader, p.owner);
  if (k == nullptr) {
    *diag = "class not found: " + std::string(p.owner);
    return false;
  }
  if (!linker->InitializeClass(k, &state)) {
    *diag = "clinit failed: " + DescribeGuestException(state.pending_exception);
    state.ClearException();
    return false;
  }
  std::vector<std::string> params;
  if (p.p0 != nullptr) params.push_back(p.p0);
  if (p.p1 != nullptr) params.push_back(p.p1);
  VMethod* m = nullptr;
  for (auto* list : {&k->direct_methods, &k->virtual_methods}) {
    for (auto& mm : *list) {
      if (mm.name == p.method && mm.IsStatic() == p.is_static && mm.param_types == params &&
          mm.return_type == p.ret) {
        m = &mm;
        break;
      }
    }
    if (m != nullptr) break;
  }
  if (m == nullptr) {
    *diag = "method not found: " + std::string(p.owner) + "." + p.method;
    return false;
  }
  Value argv[4];
  size_t argc = 0;
  if (!p.is_static) {
    VObject* self = linker->AllocObject(k);
    if (self == nullptr) {
      *diag = "alloc failed";
      return false;
    }
    VMethod* ctor = nullptr;
    for (auto& mm : k->direct_methods) {
      if (mm.name == "<init>" && !mm.IsStatic() && mm.param_types.empty() &&
          mm.return_type == "V") {
        ctor = &mm;
        break;
      }
    }
    if (ctor != nullptr) {
      Value cself{};
      cself.ref = self;
      Value cr{};
      if (!InvokeMethod(state, ctor, &cself, 1, &cr)) {
        *diag = "ctor failed: " + DescribeGuestException(state.pending_exception);
        state.ClearException();
        return false;
      }
    }
    argv[argc++].ref = self;
  }
  if (p.p0 != nullptr) {
    argv[argc] = Value{};
    if (std::strcmp(p.p0, "I") == 0) argv[argc].i = p.a0;
    argc++;
  }
  if (p.p1 != nullptr) {
    argv[argc] = Value{};
    if (std::strcmp(p.p1, "I") == 0) argv[argc].i = p.a1;
    argc++;
  }
  Value r{};
  if (!InvokeMethod(state, m, argc > 0 ? argv : nullptr, argc, &r)) {
    *diag = DescribeGuestException(state.pending_exception);
    state.ClearException();
    return false;
  }
  *got = r.i;
  return true;
}

// guest 线程（java.lang.Thread）起停辅助——R4 直跑线任务按 MainActivity
// 同形（Runnable + Thread.start）驱动。
VObject* ExamStartThread(VMState& state, ClassLinker* linker, VObject* runnable,
                         const char* name, std::string* diag) {
  VClass* tk = linker->FindClass("Ljava/lang/Thread;");
  if (tk == nullptr) {
    *diag = "no java.lang.Thread";
    return nullptr;
  }
  VObject* t = linker->AllocObject(tk);
  if (t == nullptr) {
    *diag = "thread alloc failed";
    return nullptr;
  }
  Value cargs[2] = {};
  cargs[0].ref = runnable;
  cargs[1].ref = ExamStr(linker, name);
  Value cr{};
  if (!ExamInvoke(state, linker, nullptr, "Ljava/lang/Thread;", "<init>",
                  {"Ljava/lang/Runnable;", "Ljava/lang/String;"}, "V", false, t, cargs, 2, &cr,
                  diag)) {
    return nullptr;
  }
  Value sv{};
  if (!ExamInvoke(state, linker, nullptr, "Ljava/lang/Thread;", "start", {}, "V", false, t,
                  nullptr, 0, &sv, diag)) {
    return nullptr;
  }
  return t;
}

void ExamJoinThread(VMState& state, ClassLinker* linker, VObject* thread, long long ms) {
  if (thread == nullptr) return;
  std::string diag;
  Value a{};
  a.l = ms;
  Value r{};
  ExamInvoke(state, linker, nullptr, "Ljava/lang/Thread;", "join", {"J"}, "V", false, thread, &a,
             1, &r, &diag);
}

struct ExamCheck {
  int round = 0;
  std::string name;
  bool ok = false;
  std::string detail;
};

// panel label 文本断言（前缀包含）。
void ExamTaskCheck(std::vector<ExamCheck>* checks, int round, const char* name,
                   VObject* label_obj, const char* expected_prefix) {
  ExamCheck c;
  c.round = round;
  c.name = name;
  std::string text = ExamFieldString(label_obj, "mText");
  c.ok = text.find(expected_prefix) != std::string::npos;
  c.detail = "text=\"" + text + "\" expect prefix \"" + expected_prefix + "\"";
  checks->push_back(std::move(c));
}

jstring NativeRunTargetExam(JNIEnv* env, jclass, jstring runtime_dex_path, jstring apk_path,
                            jstring round_sel) {
  const char* boot_path = env->functions->GetStringUTFChars(env, runtime_dex_path, nullptr);
  const char* app_path = env->functions->GetStringUTFChars(env, apk_path, nullptr);
  const char* rounds_c = env->functions->GetStringUTFChars(env, round_sel, nullptr);
  std::string report;

  using dexvm::runtime::ClassLinker;
  using dexvm::runtime::InternTable;
  using dexvm::runtime::VClass;
  using dexvm::runtime::VObject;
  using dexvm::runtime::VMState;

  do {
    if (boot_path == nullptr || app_path == nullptr) {
      report = "FAIL null path argument";
      break;
    }
    const std::string runtime_dex(boot_path);
    const std::string target_apk(app_path);
    const std::string round_text = rounds_c != nullptr ? rounds_c : "all";
    const std::string native_lib_dir = DirName(target_apk) + "/nativeLibDir";
    const std::string files_dir = DirName(target_apk);

    // 轮次选择（"all" / "1,3" / "R2"）
    bool round_on[9] = {};
    if (round_text == "all" || round_text.empty()) {
      for (int r = 1; r <= 8; r++) round_on[r] = true;
    } else {
      for (size_t i = 0; i < round_text.size();) {
        size_t comma = round_text.find(',', i);
        std::string tok = round_text.substr(
            i, comma == std::string::npos ? std::string::npos : comma - i);
        if (tok.rfind("R", 0) == 0) tok = tok.substr(1);
        int r = std::atoi(tok.c_str());
        if (r >= 1 && r <= 8) round_on[r] = true;
        if (comma == std::string::npos) break;
        i = comma + 1;
      }
    }

    // netty HTTP 服务面：1s 自闭（fastHttpServerFlow 同型；进程级 setenv）
    ::setenv("DEXVM_HTTP_SECONDS", "1", 1);

    ProgressClear();
    ProgressAppend("target exam: " + target_apk + " rounds=" + round_text);
    ExamDeviceContext ctx;
    ctx.native_lib_dir = native_lib_dir;
    ::mkdir(native_lib_dir.c_str(), 0755);
    std::string so_err;
    bool so_index_ok = ctx.so_index.Build(target_apk, &so_err);

    // ---- 引导 VM（apk_run 引导链：boot=runtime.dex，app=target-app APK）----
    dexvm::mem::Heap heap;
    InternTable intern;
    ClassLinker linker(&heap, &intern);
    dexvm::runtime::RegisterBuiltins(&linker);
    dexvm::runtime::RegisterFrameworkBuiltins(&linker);
    VMState state;
    state.heap = &heap;
    state.intern = &intern;
    state.linker = &linker;
    dexvm::gc::GcAttach(state);
    dexvm::runtime::EnsureOomReserve(state);

    dexvm::jni::JavaVMExt vm;
    dexvm::jni::InitJavaVMExt(&vm);
    dexvm::jni::JNIEnvExt jni_env;
    dexvm::jni::InitJNIEnvExt(&jni_env, &vm, &state);
    InstallJniTrace(&jni_env);

    std::string err;
    std::vector<std::unique_ptr<dexvm::session::Session>> sessions;
    std::vector<std::unique_ptr<dexvm::dex::DexFile>> owned_dex;

    {
      auto boot = dexvm::session::Session::Open(runtime_dex, &err);
      if (boot == nullptr || boot->dex_blobs().empty()) {
        report = "FAIL: open runtime.dex: " + err;
        break;
      }
      for (const auto& blob : boot->dex_blobs()) {
        std::string derr;
        auto dex_file = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &derr);
        if (dex_file == nullptr) {
          report = "FAIL: parse boot dex " + blob.name + ": " + derr;
          break;
        }
        linker.AddBootDexFile(dex_file.get());
        owned_dex.push_back(std::move(dex_file));
      }
      if (!report.empty()) break;
      sessions.push_back(std::move(boot));
    }
    // R7 首帧管线：boot dex 装载后登记（lib widget 类此时可 Find）。
    dexvm::framework::RegisterRenderPipeline(&linker);
    dexvm::runtime::ApplyFrameworkApiStubs(&linker);  // lib 类 API 补桩第二遍

    auto app_session = dexvm::session::Session::Open(target_apk, &err);
    if (app_session == nullptr || app_session->dex_blobs().empty()) {
      report = "FAIL: open target APK: " + err;
      break;
    }
    for (const auto& blob : app_session->dex_blobs()) {
      std::string derr;
      auto dex_file = dexvm::dex::DexFile::Open(blob.bytes.data(), blob.bytes.size(), &derr);
      if (dex_file == nullptr) {
        report = "FAIL: parse app dex " + blob.name + ": " + derr;
        break;
      }
      linker.AddAppDexFile(dex_file.get());
      owned_dex.push_back(std::move(dex_file));
    }
    if (report.rfind("FAIL", 0) == 0) break;
    sessions.push_back(std::move(app_session));

    VObject* app_loader = nullptr;
    {
      VClass* cl = linker.FindClass("Ljava/lang/ClassLoader;");
      app_loader = cl != nullptr ? linker.AllocObject(cl) : nullptr;
      if (app_loader == nullptr) {
        report = "FAIL: app loader alloc";
        break;
      }
      linker.loaders().BindObject(app_loader, linker.loaders().default_app());
      linker.loaders().default_app()->resource_zips.push_back(target_apk);
    }

    // System.loadLibrary 设备钩子（R8 真实 app 路径落点；考卷结束解除）
    ctx.vm = &vm;
    ctx.env = &jni_env;
    ctx.state = &state;
    ctx.app_loader = app_loader;
    g_exam = &ctx;
    dexvm::runtime::SetLibraryLoadHook(DeviceLibraryLoader);

    dexvm::runtime::SetGuestSchedOps(dexvm::runtime::VmSchedBackendOps());
    dexvm::runtime::SetGuestRunBudgetMs(30ll * 60 * 1000);

    std::vector<ExamCheck> checks;   // 专检（R4/R6/R7）
    std::string task_line_detail;
    std::string lifecycle_log;
    std::string phase_seq;
    dexvm::bridge::UIBridge ui;
    bool ran_all = false;
    bool vm_crash = false;
    std::string vm_crash_detail;

    // 考卷起点复位 UI 桥接 mirror（上一会话/宿主首帧的 baseline 会让本次首帧
    // present 变成 patch——考卷断言需要全量首帧树）
    dexvm::bridge::ResetUiBridgeProtocol();
    {
      CrashGuard guard;
      bool ok = guard.Run(
          [&](std::string* e) {
            (void)e;
            return dexvm::runtime::RunGuestMain(state, [&](dexvm::runtime::VMState& s) -> bool {
              // -- 宿主身份/Context 面补齐（PackageManager/ApplicationInfo/资源链；
              //    R6 计分面依赖；与 nativeRunExam 同一引导口径 semface::Complete）--
              {
                std::vector<std::string> sem_added;
                semface::Complete(s, &linker, sessions.back()->manifest(), target_apk, files_dir,
                                  native_lib_dir, &sem_added);
                // 临时目录投影为宿主 files 目录（Android app 可写面；AOSP
                // java.io.tmpdir=/data/local/tmp 对 app 不可写）
                VClass* sys_cls = linker.FindClass("Ljava/lang/System;");
                if (sys_cls != nullptr) {
                  VMethod* setp = nullptr;
                  for (auto& m : sys_cls->direct_methods) {
                    if (m.name == "setProperty" && m.IsStatic() && m.param_types.size() == 2 &&
                        m.param_types[0] == "Ljava/lang/String;" &&
                        m.param_types[1] == "Ljava/lang/String;") {
                      setp = &m;
                      break;
                    }
                  }
                  if (setp != nullptr) {
                    Value sa[2] = {};
                    sa[0].ref = linker.AllocString(u"java.io.tmpdir");
                    sa[1].ref = linker.AllocString(
                        std::u16string(files_dir.begin(), files_dir.end()));
                    Value sr{};
                    dexvm::runtime::InvokeMethod(s, setp, sa, 2, &sr);
                  }
                }
              }
              // ---- 表驱动哨兵（R1-R6/R8；R4 mappedBuffer、R6 intent/binder、R8 a-g）----
              for (int i = 0; i < dexvm::tests::kTargetExamProbeCount; i++) {
                const dexvm::tests::TargetExamProbe& p = dexvm::tests::kTargetExamProbes[i];
                if (!round_on[p.round]) continue;
                int32_t got = 0;
                std::string diag;
                bool pok = ExamTableProbe(s, &linker, app_loader, p, &got, &diag);
                bool pass = pok && got == p.expect;
                AppendFmt(&report, "%s R%d %s.%s [%s]", pass ? "PASS:" : "FAIL:", p.round,
                          p.owner, p.method, p.note);
                if (pok && !pass) AppendFmt(&report, " got %d expect %d", got, p.expect);
                if (!pok) AppendFmt(&report, " diag: %s", diag.c_str());
                report += "\n";
                ProgressAppend(std::string(pass ? "PASS " : "FAIL ") + "R" +
                               std::to_string(p.round) + " " + p.owner + "." + p.method +
                               (pok ? "" : " diag: " + diag));
                ExamCheck c;
                c.round = p.round;
                c.name = std::string(p.owner) + "." + p.method;
                c.ok = pass;
                c.detail = pok ? ("got " + std::to_string(got)) : diag;
                checks.push_back(std::move(c));
              }

              // ---- R4 直跑线任务（MainActivity 同形：Runnable + Thread）----
              if (round_on[4]) {
                std::string diag;
                Value pr{};
                VClass* panel_k = linker.FindClass(&s, app_loader, "Lcom/coke/target/RuntimePanel;");
                VObject* panel = panel_k != nullptr ? linker.AllocObject(panel_k) : nullptr;
                Value ctx_null{};
                bool panel_ok =
                    panel != nullptr &&
                    ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimePanel;", "<init>",
                               {"Landroid/content/Context;"}, "V", false, panel, &ctx_null, 1,
                               &pr, &diag);
                VClass* file_k = linker.FindClass("Ljava/io/File;");
                VObject* file = file_k != nullptr ? linker.AllocObject(file_k) : nullptr;
                Value fargs[1] = {};
                fargs[0].ref = ExamStr(&linker, files_dir);
                bool file_ok =
                    file != nullptr &&
                    ExamInvoke(s, &linker, nullptr, "Ljava/io/File;", "<init>",
                               {"Ljava/lang/String;"}, "V", false, file, fargs, 1, &pr, &diag);
                ExamBreadcrumb("taskline setup panel=%d file=%d", panel_ok ? 1 : 0,
                               file_ok ? 1 : 0);
                if (!panel_ok || !file_ok) {
                  ExamCheck c;
                  c.round = 4;
                  c.name = "taskline-setup";
                  c.ok = false;
                  c.detail = diag;
                  checks.push_back(std::move(c));
                } else {
                  // FileTask（同步直跑：run() 在主 guest 任务）
                  std::string fd_diag;
                  VClass* ft_k = linker.FindClass(&s, app_loader, "Lcom/coke/target/RuntimeFileTask;");
                  VObject* ft = ft_k != nullptr ? linker.AllocObject(ft_k) : nullptr;
                  Value targs[2] = {};
                  targs[0].ref = panel;
                  targs[1].ref = file;
                  bool ft_ok =
                      ft != nullptr &&
                      ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeFileTask;",
                                 "<init>", {"Lcom/coke/target/RuntimePanel;", "Ljava/io/File;"},
                                 "V", false, ft, targs, 2, &pr, &fd_diag) &&
                      ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeFileTask;",
                                 "run", {}, "V", false, ft, nullptr, 0, &pr, &fd_diag);
                  ExamCheck c;
                  c.round = 4;
                  c.name = "taskline-file";
                  c.ok = ft_ok;
                  c.detail = ft_ok ? "run ok" : fd_diag;
                  checks.push_back(std::move(c));
                  ExamBreadcrumb("taskline file done ok=%d", ft_ok ? 1 : 0);
                  ExamTaskCheck(&checks, 4, "taskline-file-text",
                                ExamFieldRef(panel, "fileLabel"), "Guest files");

                  // IoTask：createPipe + reader/writer 双线程 -> ioStatus TextView
                  VClass* tv_k = linker.FindClass("Landroid/widget/TextView;");
                  VObject* io_label = tv_k != nullptr ? linker.AllocObject(tv_k) : nullptr;
                  ExamInvoke(s, &linker, app_loader, "Landroid/widget/TextView;", "<init>",
                             {"Landroid/content/Context;"}, "V", false, io_label, &ctx_null, 1,
                             &pr, &diag);
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeIoTask;",
                             "createPipe", {}, "V", true, nullptr, nullptr, 0, &pr, &diag);
                  VClass* io_k = linker.FindClass(&s, app_loader, "Lcom/coke/target/RuntimeIoTask;");
                  VObject* io_reader = io_k != nullptr ? linker.AllocObject(io_k) : nullptr;
                  VObject* io_writer = io_k != nullptr ? linker.AllocObject(io_k) : nullptr;
                  Value iargs_r[2] = {};
                  iargs_r[0].ref = io_label;
                  iargs_r[1].i = 0;
                  Value iargs_w[2] = {};
                  iargs_w[0].ref = io_label;
                  iargs_w[1].i = 1;
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeIoTask;", "<init>",
                             {"Landroid/widget/TextView;", "Z"}, "V", false, io_reader, iargs_r,
                             2, &pr, &diag);
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeIoTask;", "<init>",
                             {"Landroid/widget/TextView;", "Z"}, "V", false, io_writer, iargs_w,
                             2, &pr, &diag);
                  VObject* io_r_thread =
                      ExamStartThread(s, &linker, io_reader, "exam-io-reader", &diag);
                  VObject* io_w_thread =
                      ExamStartThread(s, &linker, io_writer, "exam-io-writer", &diag);
                  ExamJoinThread(s, &linker, io_w_thread, 8000);
                  ExamJoinThread(s, &linker, io_r_thread, 8000);
                  ExamBreadcrumb("taskline io done");
                  ExamTaskCheck(&checks, 4, "taskline-io", io_label, "Guest pipe IO");

                  // MonitorTask：waiter + notifier -> panel.monitorLabel
                  VClass* mon_k =
                      linker.FindClass(&s, app_loader, "Lcom/coke/target/RuntimeMonitorTask;");
                  VObject* mon_w = mon_k != nullptr ? linker.AllocObject(mon_k) : nullptr;
                  VObject* mon_n = mon_k != nullptr ? linker.AllocObject(mon_k) : nullptr;
                  Value margs_w[2] = {};
                  margs_w[0].ref = panel;
                  margs_w[1].i = 0;
                  Value margs_n[2] = {};
                  margs_n[0].ref = panel;
                  margs_n[1].i = 1;
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeMonitorTask;",
                             "<init>", {"Lcom/coke/target/RuntimePanel;", "Z"}, "V", false, mon_w,
                             margs_w, 2, &pr, &diag);
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeMonitorTask;",
                             "<init>", {"Lcom/coke/target/RuntimePanel;", "Z"}, "V", false, mon_n,
                             margs_n, 2, &pr, &diag);
                  VObject* mon_w_thread =
                      ExamStartThread(s, &linker, mon_w, "exam-monitor-waiter", &diag);
                  VObject* mon_n_thread =
                      ExamStartThread(s, &linker, mon_n, "exam-monitor-notifier", &diag);
                  ExamJoinThread(s, &linker, mon_n_thread, 8000);
                  ExamJoinThread(s, &linker, mon_w_thread, 8000);
                  ExamBreadcrumb("taskline monitor done");
                  ExamTaskCheck(&checks, 4, "taskline-monitor",
                                ExamFieldRef(panel, "monitorLabel"), "Guest monitor: 73");

                  // SocketTask：server + client -> panel.socketLabel（"Guest socket: "）
                  VClass* sock_k =
                      linker.FindClass(&s, app_loader, "Lcom/coke/target/RuntimeSocketTask;");
                  VObject* sock_s = sock_k != nullptr ? linker.AllocObject(sock_k) : nullptr;
                  VObject* sock_c = sock_k != nullptr ? linker.AllocObject(sock_k) : nullptr;
                  Value sargs_s[2] = {};
                  sargs_s[0].ref = panel;
                  sargs_s[1].i = 1;
                  Value sargs_c[2] = {};
                  sargs_c[0].ref = panel;
                  sargs_c[1].i = 0;
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeSocketTask;",
                             "<init>", {"Lcom/coke/target/RuntimePanel;", "Z"}, "V", false,
                             sock_s, sargs_s, 2, &pr, &diag);
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeSocketTask;",
                             "<init>", {"Lcom/coke/target/RuntimePanel;", "Z"}, "V", false,
                             sock_c, sargs_c, 2, &pr, &diag);
                  VObject* sock_s_thread =
                      ExamStartThread(s, &linker, sock_s, "exam-socket-server", &diag);
                  VObject* sock_c_thread =
                      ExamStartThread(s, &linker, sock_c, "exam-socket-client", &diag);
                  ExamJoinThread(s, &linker, sock_c_thread, 10000);
                  ExamJoinThread(s, &linker, sock_s_thread, 10000);
                  ExamBreadcrumb("taskline socket done");
                  ExamTaskCheck(&checks, 4, "taskline-socket",
                                ExamFieldRef(panel, "socketLabel"), "Guest socket");

                  // HttpTask：手写 HTTP/1.1 server + client -> panel.httpLabel
                  VClass* http_k =
                      linker.FindClass(&s, app_loader, "Lcom/coke/target/RuntimeHttpTask;");
                  VObject* http_s = http_k != nullptr ? linker.AllocObject(http_k) : nullptr;
                  VObject* http_c = http_k != nullptr ? linker.AllocObject(http_k) : nullptr;
                  Value hargs_s[2] = {};
                  hargs_s[0].ref = panel;
                  hargs_s[1].i = 1;
                  Value hargs_c[2] = {};
                  hargs_c[0].ref = panel;
                  hargs_c[1].i = 0;
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeHttpTask;",
                             "<init>", {"Lcom/coke/target/RuntimePanel;", "Z"}, "V", false,
                             http_s, hargs_s, 2, &pr, &diag);
                  ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeHttpTask;",
                             "<init>", {"Lcom/coke/target/RuntimePanel;", "Z"}, "V", false,
                             http_c, hargs_c, 2, &pr, &diag);
                  VObject* http_s_thread =
                      ExamStartThread(s, &linker, http_s, "exam-http-server", &diag);
                  VObject* http_c_thread =
                      ExamStartThread(s, &linker, http_c, "exam-http-client", &diag);
                  ExamJoinThread(s, &linker, http_c_thread, 10000);
                  ExamJoinThread(s, &linker, http_s_thread, 10000);
                  ExamBreadcrumb("taskline http done");
                  ExamTaskCheck(&checks, 4, "taskline-http",
                                ExamFieldRef(panel, "httpLabel"), "Guest HTTP");
                }
              }

              // ---- R6 生命周期链（AOSP 顺序；lifecycleLog token 契约）+ R7 首帧 ----
              if (round_on[6] || round_on[7]) {
                auto cfg = dexvm::framework::ConfigFromManifest(sessions.back()->manifest());
                dexvm::framework::LifecycleDriver driver(s, app_loader);
                AttachProgressObserver(driver);
                driver.set_first_frame_hook([&](dexvm::runtime::VObject* activity,
                                                const dexvm::framework::PhaseRunner& run_phase,
                                                std::string* error) {
                  return dexvm::framework::RunFirstFramePipeline(s, activity, &ui,
                                                                 kGuestWindowWidth,
                                                                 kGuestWindowHeight, run_phase,
                                                                 error);
                });
                bool ran = driver.Run(cfg);
                for (const auto& p : driver.phases()) {
                  phase_seq += p.name + " ";
                }
                if (round_on[6]) {
                  ExamCheck c;
                  c.round = 6;
                  c.name = "lifecycle-chain";
                  c.ok = ran;
                  c.detail = ran ? phase_seq : driver.error();
                  checks.push_back(std::move(c));

                  // lifecycleLog token 序（字段名契约；lifecycle_smoke 同口径）
                  VClass* app_cls =
                      linker.FindClass(dexvm::session::DotToDescriptor(cfg.application_class));
                  for (VClass* k = app_cls; k != nullptr && lifecycle_log.empty();
                       k = k->super_class) {
                    for (const auto& f : k->static_fields) {
                      if (f.name == "lifecycleLog" && f.is_static &&
                          f.offset < app_cls->static_storage.size()) {
                        const dexvm::runtime::Value& slot = app_cls->static_storage[f.offset];
                        if (slot.ref != nullptr) {
                          lifecycle_log =
                              static_cast<dexvm::runtime::VString*>(slot.ref)->ToModifiedUtf8();
                        }
                        break;
                      }
                    }
                  }
                  ExamCheck c2;
                  c2.round = 6;
                  c2.name = "lifecycleLog-tokens";
                  const char* want =
                      "attachBaseContext;provider.onCreate;onCreate;activity.onCreate;"
                      "activity.onStart;activity.onResume;";
                  c2.ok = lifecycle_log == want;
                  c2.detail = "log=\"" + lifecycle_log + "\"";
                  checks.push_back(std::move(c2));

                  VObject* activity = driver.activity();
                  Value pctx{};
                  pctx.ref = activity;
                  Value pm{};
                  std::string diag;
                  // fixture 实例方法面：new RuntimeLibraryCompatibilityFixture()
                  VClass* compat_k = linker.FindClass(
                      &s, app_loader, "Lcom/coke/target/RuntimeLibraryCompatibilityFixture;");
                  VObject* compat = compat_k != nullptr ? linker.AllocObject(compat_k) : nullptr;
                  bool pm_ok = activity != nullptr && compat != nullptr;
                  if (pm_ok) {
                    Value cr{};
                    pm_ok = ExamInvoke(s, &linker, app_loader,
                                       "Lcom/coke/target/RuntimeLibraryCompatibilityFixture;",
                                       "<init>", {}, "V", false, compat, nullptr, 0, &cr, &diag);
                  }
                  pm_ok = pm_ok &&
                      ExamInvoke(s, &linker, app_loader,
                                 "Lcom/coke/target/RuntimeLibraryCompatibilityFixture;",
                                 "packageManagerFlow", {"Landroid/content/Context;"}, "I", false,
                                 compat, &pctx, 1, &pm, &diag);
                  ExamCheck c3;
                  c3.round = 6;
                  c3.name = "packageManagerFlow";
                  c3.ok = pm_ok && pm.i == 103;
                  c3.detail = pm_ok ? ("got " + std::to_string(pm.i)) : diag;
                  checks.push_back(std::move(c3));

                  Value sp{};
                  std::string diag2;
                  bool sp_ok =
                      activity != nullptr &&
                      ExamInvoke(s, &linker, app_loader, "Lcom/coke/target/RuntimeAndroidSpecials;",
                                 "probe", {"Landroid/content/Context;"},
                                 "Ljava/lang/String;", true, nullptr, &pctx, 1, &sp, &diag2);
                  std::string sp_text;
                  if (sp_ok && sp.ref != nullptr) {
                    sp_text =
                        static_cast<dexvm::runtime::VString*>(sp.ref)->ToModifiedUtf8();
                  }
                  ExamCheck c4;
                  c4.round = 6;
                  c4.name = "androidSpecials-bundle-intent";
                  c4.ok = sp_ok && sp_text.find("bundle=127") != std::string::npos &&
                          sp_text.find("intent=15") != std::string::npos;
                  c4.detail = sp_ok ? sp_text : diag2;
                  checks.push_back(std::move(c4));
                }
                if (round_on[7]) {
                  // R7 桥接出画：首帧标记 + envelope 结构（revision/字段）+ guest 文本
                  ExamCheck c1;
                  c1.round = 7;
                  c1.name = "first-frame-mark";
                  c1.ok = ui.first_frame_marked() && ui.view_tree_present_count() >= 1;
                  c1.detail = "marked=" + std::to_string(ui.first_frame_marked()) +
                              " presents=" + std::to_string(ui.view_tree_present_count());
                  checks.push_back(std::move(c1));

                  // 断言取首个全量快照（首帧基线；末条常为 patch，节点/文本在
                  // 基线里才完整——patch 是增量维护形）
                  const std::vector<uint8_t>& base_bytes = ui.first_full_tree().empty()
                                                               ? ui.last_view_tree()
                                                               : ui.first_full_tree();
                  dexvm::bridge::ViewSnapshot full;
                  dexvm::bridge::ViewPatch patch;
                  std::vector<dexvm::bridge::DrawCommand> draw;
                  uint32_t revision = 0;
                  bool is_patch = false;
                  bool parsed = !base_bytes.empty() &&
                                dexvm::bridge::ParseEnvelope(base_bytes, &full, &patch, &draw,
                                                             &revision, &is_patch);
                  ExamCheck c2;
                  c2.round = 7;
                  c2.name = "bridge-envelope";
                  c2.ok = parsed && revision >= 1 &&
                          (!full.nodes.empty() || !patch.ops.empty());
                  c2.detail = parsed
                                  ? "revision=" + std::to_string(revision) +
                                        (is_patch ? " patch" : " full") +
                                        " nodes=" + std::to_string(full.nodes.size()) +
                                        " patchOps=" + std::to_string(patch.ops.size()) +
                                        " drawCmds=" + std::to_string(draw.size()) +
                                        " presents=" + std::to_string(ui.view_tree_present_count())
                                  : "envelope parse failed";
                  checks.push_back(std::move(c2));

                  bool has_text_view = false;
                  std::string texts;
                  for (const auto& n : full.nodes) {
                    for (const auto& prop : n.props) {
                      if (prop.key == dexvm::bridge::kPropText && !prop.value.s.empty()) {
                        has_text_view = true;
                        // 扫描全量文本（资源布局树文本多，截断会把已知标记切掉）
                        texts += "[" + n.class_name + ":\"" + prop.value.s + "\"] ";
                      }
                    }
                  }
                  ExamCheck c3;
                  c3.round = 7;
                  c3.name = "bridge-guest-text";
                  // 便携首帧树（"target ok"）或直跑线树（panel/status 文本）均算出画
                  bool has_known_text =
                      base_bytes.empty()
                          ? false
                          : (texts.find("target ok") != std::string::npos ||
                             texts.find("Programmatic VM panel") != std::string::npos ||
                             texts.find("Android specials") != std::string::npos ||
                             texts.find("Guest") != std::string::npos ||
                             texts.find("UI cycle") != std::string::npos);
                  c3.ok = parsed && has_text_view && has_known_text;
                  c3.detail = "texts: " + texts;
                  checks.push_back(std::move(c3));
                }
              }

              ran_all = true;
              if (const dexvm::runtime::GuestSchedOps* sched = dexvm::runtime::GuestSched()) {
                sched->request_stop();
              }
              return true;
            });
          },
          &vm_crash_detail);
      if (!ok) {
        vm_crash = true;
        if (vm_crash_detail.empty()) {
          const char* reason = dexvm::runtime::GuestRunFailureReason();
          vm_crash_detail = std::string("guest execution failed (") +
                            (reason != nullptr && reason[0] != 0 ? reason
                                                                : "RunGuestMain returned false") +
                            ")";
        }
      }
      dexvm::runtime::GuestRuntimeReset(&state);
    }

    // ---- 逐轮汇总（表探针 + 专检；[Rn] 行 = tools 解析面）----
    int round_pass[9] = {};
    int round_total[9] = {};
    for (int i = 0; i < dexvm::tests::kTargetExamProbeCount; i++) {
      const dexvm::tests::TargetExamProbe& p = dexvm::tests::kTargetExamProbes[i];
      if (!round_on[p.round]) continue;
      // 表探针结果已逐条进 report；计数从 checks（表探针同形记录）来
    }
    for (const ExamCheck& c : checks) {
      if (c.round < 1 || c.round > 8) continue;
      round_total[c.round]++;
      if (c.ok) round_pass[c.round]++;
    }
    // 表探针（也进 checks）已含；dedup 不需要——表探针每条也 push 过 checks

    AppendFmt(&report, "\n== per-round verdicts ==\n");
    int rounds_green = 0;
    int rounds_run = 0;
    for (int r = 1; r <= 8; r++) {
      if (!round_on[r] || round_total[r] == 0) {
        if (round_on[r]) {
          AppendFmt(&report, "[R%d] SKIP no checks selected\n", r);
        }
        continue;
      }
      rounds_run++;
      bool green = round_pass[r] == round_total[r] && !vm_crash;
      if (green) rounds_green++;
      AppendFmt(&report, "[R%d] %s %d/%d (%s)\n", r, green ? "PASS" : "FAIL", round_pass[r],
                round_total[r], dexvm::tests::kRoundNames[r]);
    }

    AppendFmt(&report, "\n== round check details ==\n");
    for (const ExamCheck& c : checks) {
      AppendFmt(&report, "  R%d %s %s %s\n", c.round, c.ok ? "ok  " : "FAIL", c.name.c_str(),
                c.detail.c_str());
    }

    // R8 加固 .so 加载面记录（guest System.loadLibrary -> LibraryLoadHook）
    if (round_on[8]) {
      AppendFmt(&report, "\n-- R8 native loads (guest System.loadLibrary, %zu records) --\n",
                ctx.log.size());
      for (const LibLoadRecord& l : ctx.log) {
        AppendFmt(&report, "  %s -> %s %s %s\n", l.name.c_str(), l.path.c_str(),
                  l.ok ? "ok" : "FAIL", l.detail.c_str());
      }
      AppendFmt(&report, "apk native libs index: %s\n",
                so_index_ok ? "ok" : ("FAIL " + so_err).c_str());
    }

    AppendFmt(&report, "\nboot: %s (classes %zu)\n", runtime_dex.c_str(),
              linker.all_classes().size());
    AppendFmt(&report, "target: %s\n", target_apk.c_str());
    if (vm_crash) {
      AppendFmt(&report, "vm crash: %s\n", vm_crash_detail.c_str());
    }
    AppendFmt(&report, "rounds green: %d/%d\n", rounds_green, rounds_run);
    AppendFmt(&report, "RESULT: %s\n",
              (rounds_green == rounds_run && rounds_run > 0 && !vm_crash) ? "ALL GREEN"
                                                                         : "GAPS PRESENT");

    dexvm::runtime::SetLibraryLoadHook(nullptr);
    g_exam = nullptr;
  } while (false);

  if (boot_path != nullptr) env->functions->ReleaseStringUTFChars(env, runtime_dex_path, boot_path);
  if (app_path != nullptr) env->functions->ReleaseStringUTFChars(env, apk_path, app_path);
  if (rounds_c != nullptr) env->functions->ReleaseStringUTFChars(env, round_sel, rounds_c);
  return env->functions->NewStringUTF(env, report.c_str());
}
