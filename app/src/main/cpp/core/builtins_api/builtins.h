#pragma once

#include "core/builtins_api/common.h"

namespace nestvm::runtime {

void AssertBuiltinRegistration(const std::vector<VClass*>& all, const std::vector<std::string>& manifest, const char* registrar);
void BindWellKnownNatives(VClass* klass);
const std::vector<std::string>& BuiltinClassManifest();
const std::vector<std::string>& CoreBuiltinClassManifest();
bool ExtractDexBytes(const Value& v, std::vector<std::vector<uint8_t>>* out, std::string* err);
const std::vector<std::string>& FrameworkBuiltinClassManifest();
LibraryLoader GetLibraryLoader();
bool IsClinitFailed(const VMState* state, const VClass* klass);
bool IsNullArg(const Value& v);
std::string Mutf8Arg(const Value& v);
void NoteClinitFailure(VMState* state, VClass* klass);
bool ReadDexPathBytes(const std::string& path, std::vector<std::vector<uint8_t>>* out, std::string* err);
void RegisterBuiltins(ClassLinker* linker);
void SetLibraryLoader(LibraryLoader loader);
void SetMessagePump(MessagePump pump);
std::vector<std::string> SplitPathList(const std::string& s);
void UpgradeBareOomIfExhausted(VMState& state);
bool VerifyBuiltinClassSet(const std::vector<std::string>& registered, const std::vector<std::string>& manifest, std::string* error);

}  // namespace nestvm::runtime
