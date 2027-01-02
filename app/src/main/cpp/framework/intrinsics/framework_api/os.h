#pragma once

#include "framework/intrinsics/framework_api/common.h"

namespace nestvm::runtime {


// java.security.VmDigest：lib sun.security.provider.* 的原生摘要桥（framework_digest.cc）。
Value VmDigestCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestUpdate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestDigest(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestReset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// java.util.VmLinkedList：lib LinkedList 节点遍历原生桥（framework_collections.cc）。
Value VmLinkedListGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLinkedListNode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// android.graphics.VmHostFonts：字体/文本度量桥（framework_font.cc）。
// android.util.Log 的宿主输出窄缝（guest 的 Log 在 lib，只借 logcat 写入）。
Value VmHostLogPrintln(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok);
Value VmHostFontsAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostFontsCreateFromFamily(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value VmHostFontsCreateFromFile(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value VmHostFontsMaterializeAssetFont(VMState& state, VObject* self, const Value* args,
                                      size_t n, bool* ok);
Value VmHostFontsRestyle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostFontsCreateFromResource(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value VmHostFontsMeasureText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostFontsFontMetrics(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmHostFontsSystemFontTable(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value VmHostFontsShapeTextRun(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value VmLooperPrepare(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLooperMyLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLooperGetMainLooper(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value VmLooperPrepareForThread(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value VmLooperUptimeMillis(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value VmLooperNoteIdleRun(VMState& state, VObject* self, const Value* args, size_t n,
                          bool* ok);
Value VmLooperWake(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLooperIsPumping(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsGetPpid(VMState& state, VObject* self, const Value* args, size_t n,
                bool* ok);
Value OsMyUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMyGid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsReadlink(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsLseek(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsPosixFallocate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMunmap(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMprotect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMsync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMadvise(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMunlock(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsFtruncate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsFsync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsFdatasync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsSocket(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsConnect(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsDup(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsChmod(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsLstat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsGetxattr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsUname(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsSysconf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsAccess(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsSetenv(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsSymlink(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsStatvfs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessKillProcess(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyTid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyUserHandle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// android.os.Process.setThreadPriority / getThreadPriority：把 guest 的
// THREAD_PRIORITY_*（Linux nice 值）落到承载当前 guest 线程的宿主线程上。
Value ProcessSetThreadPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessSetThreadPriorityForTid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessGetThreadPriority(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace nestvm::runtime
