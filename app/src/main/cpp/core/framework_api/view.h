#pragma once

#include "core/framework_api/common.h"

namespace dexvm::runtime {

Value LLSetOrientation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LLGetOrientation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LLSetGravity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value LLGetGravity(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVGetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVSetTextRes(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVSetText(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVSetTextSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVSetTextSizeUnit(VMState& state, VObject* self, const Value* args, size_t n,
                        bool* ok);
Value VGAddView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGAddView2(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGRemoveViewAt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetChildAt(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetChildCount(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGRemoveAllViews(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// 容器 LayoutParams 工厂（generateLayoutParams/generateDefaultLayoutParams）：
// LP 类 = self 描述符 + "$LayoutParams"（AOSP 各容器自有 LP 类型）；无参形给
// WRAP_CONTENT；带 ViewGroup$LayoutParams 源参形复制 width/height/margins。
Value VGGenerateLayoutParams(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value VGCheckLayoutParams(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value TVGetFilters(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetWindowInsetsController(VMState& state, VObject* self, const Value* args, size_t n,
                                    bool* ok);
Value VGGetChildMeasureSpec(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGSetClipChildren(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetClipChildren(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGSetClipToPadding(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetClipToPadding(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetPaddingBottom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetPaddingLeft(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetPaddingRight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGGetPaddingTop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGMeasureChild(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGRemoveView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value VGAttachViewToParent(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value VGDetachViewFromParent(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value VGDetachViewFromParentIdx(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value VGRemoveDetachedView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewAnimate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewCombineMeasuredStates(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewFindViewById(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetAlpha(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetBottom(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetId(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetLayoutParams(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetLeft(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetParent(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewHasWindowFocus(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewDispatchWindowFocusChanged(VMState& state, VObject* self, const Value* args, size_t n,
                                     bool* ok);
Value ViewGetViewTreeObserver(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value ViewGetViewTreeObserverProbe(VMState& state, VObject* self, const Value* args, size_t n,
                                   bool* ok);
Value ViewGetRight(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetScrollX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetScrollY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetTag0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetTagKeyed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetTop(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetVisibility(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewInvalidate(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewIsLayoutRequested(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value ViewPerformClick(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewPerformLongClick(VMState& state, VObject* self, const Value* args, size_t n,
                           bool* ok);
Value ViewSetOnLongClickListener(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value ViewPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewRemoveCallbacks(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewRequestLayout(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewResolveSize(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetAlpha(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetLayoutParams(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetScrollX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetScrollY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetFitsSystemWindows(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value ViewGetFitsSystemWindows(VMState& state, VObject* self, const Value* args, size_t n,
                               bool* ok);
Value ViewSetOnApplyWindowInsetsListener(VMState& state, VObject* self, const Value* args,
                                         size_t n, bool* ok);
Value ViewGetRootWindowInsets(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value ViewRequestApplyInsets(VMState& state, VObject* self, const Value* args, size_t n,
                             bool* ok);
Value ViewScrollTo(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewScrollBy(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewOverScrollBy(VMState& state, VObject* self, const Value* args, size_t n,
                       bool* ok);
Value ViewSetTag0(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetTagKeyed(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetTranslationX(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetTranslationY(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetVisibility(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetBackground(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewOnScrollChanged(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetContext(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewInit(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetPadding(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewPost(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewPostOnAnimation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
// View 展示态侧表（selected/activated/rotation/contentDescription）+ ViewGroup 查找
Value ViewGroupIndexOfChild(VMState& state, VObject* self, const Value* args, size_t n,
                            bool* ok);
Value ViewSetSelected(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewIsSelected(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetActivated(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewIsActivated(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetRotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetRotation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewSetAnimation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewGetAnimation(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value ViewStartAnimation(VMState& state, VObject* self, const Value* args, size_t n,
                         bool* ok);
Value ViewClearAnimation(VMState& state, VObject* self, const Value* args, size_t n,
                         bool* ok);
Value ViewGroupSetLayoutAnimation(VMState& state, VObject* self, const Value* args,
                                  size_t n, bool* ok);
Value ViewGroupStartLayoutAnimation(VMState& state, VObject* self, const Value*,
                                    size_t, bool* ok);
Value ViewGroupSetLayoutTransition(VMState& state, VObject* self, const Value* args,
                                   size_t n, bool* ok);
Value ViewGroupGetLayoutTransition(VMState& state, VObject* self, const Value*, size_t,
                                   bool* ok);
Value ViewSetContentDescription(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);
Value ViewGetContentDescription(VMState& state, VObject* self, const Value* args, size_t n,
                                bool* ok);

}  // namespace dexvm::runtime
