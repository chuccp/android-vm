#pragma once

#include "core/framework_api/common.h"

namespace dexvm::runtime {


// java.security.VmDigest：lib sun.security.provider.* 的原生摘要桥（framework_digest.cc）。
Value VmDigestCreate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestUpdate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestDigest(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestReset(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmDigestClose(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// java.util.VmLinkedList：lib LinkedList 节点遍历原生桥（framework_collections.cc）。
Value VmLinkedListGet(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmLinkedListNode(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

// android.graphics.VmFonts：字体/文本度量桥（framework_font.cc）。
Value VmFontsAvailable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFontsCreateFromFamily(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value VmFontsCreateFromFile(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value VmFontsRestyle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFontsCreateFromResource(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value VmFontsMeasureText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VmFontsFontMetrics(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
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
Value OsMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsGetPpid(VMState& state, VObject* self, const Value* args, size_t n,
                bool* ok);
Value OsMyUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMyGid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsReadlink(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsLstat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsGetxattr(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsUname(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsSysconf(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsAccess(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsSymlink(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsStatvfs(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyTid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyUid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ProcessMyUserHandle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);

}  // namespace dexvm::runtime
