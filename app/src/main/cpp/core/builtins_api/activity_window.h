#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

// android.view.Window（framework_activity_window.cc；覆写面落点 BindWellKnownNatives）
Value WindowGetDecorView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowSetContentView(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowGetCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
void NoteWindowOwner(VMState& state, VObject* window, VObject* activity);
Value WindowSetDecorFitsSystemWindows(VMState& state, VObject* self, const Value* args, size_t n,
                                      bool* ok);
Value WindowSetStatusBarColor(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value WindowSetCallback(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowFindViewById(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowInsetsHostShow(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowInsetsHostHide(VMState& state, VObject* self, const Value* args, size_t n, bool* ok);
Value WindowInsetsHostAppearance(VMState& state, VObject* self, const Value* args, size_t n,
                                 bool* ok);
Value WindowInsetsHostSystemUiVisibility(VMState& state, VObject* self, const Value* args,
                                         size_t n, bool* ok);
Value WindowInsetsHostWindowFlags(VMState& state, VObject* self, const Value* args, size_t n,
                                  bool* ok);
Value WindowInsetsHostStatusBarColor(VMState& state, VObject* self, const Value* args, size_t n,
                                     bool* ok);
Value WindowInsetsHostShowIme(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value WindowInsetsHostHideIme(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);
Value WindowInsetsHostApplied(VMState& state, VObject* self, const Value* args, size_t n,
                              bool* ok);

}  // namespace nestvm::runtime
