#pragma once

#include "core/framework_api/common.h"

#include <vector>

namespace dexvm::runtime {

// android.database.sqlite.VmHostSqlite: guest SQLiteDatabase -> host bridge.
void RegisterSqliteBuiltins(ClassLinker* linker, std::vector<VClass*>& all,
                            VClass* object, uint32_t pub, uint32_t stat);

// Context.openOrCreateDatabase(name, mode, factory[, errorHandler])
Value CtxOpenOrCreateDatabase(VMState& state, VObject* self, const Value* args,
                              size_t n, bool* ok);

}  // namespace dexvm::runtime