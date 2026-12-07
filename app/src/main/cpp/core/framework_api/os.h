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
Value HandlerDispatchMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerGetLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerHandleMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerHasCallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerHasMessages(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerCreateAsync(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerCreateAsyncCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerInit0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerInitCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerInitLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerInitLooperCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerObtainMessage0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerObtainMessageWhat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerObtainMessageWhatArg1Arg2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerObtainMessageWhatArg1Arg2Obj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerObtainMessageWhatArg1Obj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerObtainMessageWhatObj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerPostAtFrontOfQueue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerPostAtTime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerPostDelayed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerRemoveCallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerRemoveCallbacksAndMessages(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerRemoveMessages(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerSendEmptyMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerSendEmptyMessageAtTime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerSendMessage(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerSendMessageAtFrontOfQueue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerSendMessageAtTime(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value HandlerSendMessageDelayed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperGetMainLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperGetQueue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperGetThread(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperLoop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperMyLooper(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperMyQueue(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperPrepare(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperPrepareMain(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperQuit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LooperQuitSafely(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgCopyFrom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgGetCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgGetData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgGetTarget(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgGetWhen(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgIsAsynchronous(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtain0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainHandler(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainHandlerRunnable(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainHandlerWhat(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainHandlerWhatArg1Arg2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainHandlerWhatArg1Arg2Obj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainHandlerWhatObj(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgObtainOrig(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgPeekData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgRecycle(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgSendToTarget(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgSetAsynchronous(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgSetData(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value MsgSetTarget(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value OsMyPid(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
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
