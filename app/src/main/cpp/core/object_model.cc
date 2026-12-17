// 对象模型辅助（docs 02 章布局语义）
#include "core/vm_types.h"

#include <algorithm>

namespace dexvm::runtime {

std::string VString::ToModifiedUtf8() const {
  std::string out;
  out.reserve(length);
  for (int32_t i = 0; i < length; i++) {
    uint16_t c = chars()[i];
    if (c != 0 && c < 0x80) {
      out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (c >> 6)));
      out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xE0 | (c >> 12)));
      out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
  }
  return out;
}

bool VMethod::IsStatic() const { return (access_flags & 0x8) != 0; }

bool VMethod::IsDirect() const {
  // static / private / <init> / <clinit>
  return IsStatic() || (access_flags & 0x2) != 0 || name == "<init>" || name == "<clinit>";
}

VMethod* VClass::GetVTableEntry(uint32_t vtable_idx) const {
  if (vtable_idx >= vtable.size()) return nullptr;
  return vtable[vtable_idx];
}

namespace {
bool SameSignature(const VMethod& a, const VMethod& b) {
  return a.name == b.name && a.return_type == b.return_type && a.param_types == b.param_types;
}

// JVMS 5.4.5 / ART method-override rules: a package-private method may only
// be overridden by a method in the same runtime package. Without this check,
// an unrelated public method with the same signature (e.g. an app helper
// class declaring its own setRecyclerView(RecyclerView) while the AndroidX
// base method is package-private) is wrongly selected by virtual dispatch.
bool CanOverride(const VMethod& base, const VClass* candidate_class) {
  // Synthetic lookup probes (e.g. lifecycle/reflection helpers) have no
  // declaring class; keep their name+signature-only semantics.
  if (base.declaring == nullptr) return true;
  if ((base.access_flags & 0x2) != 0) return false;  // private
  if ((base.access_flags & 0x1) != 0 || (base.access_flags & 0x4) != 0) {
    return true;  // public / protected
  }
  const std::string& base_desc =
      base.declaring != nullptr ? base.declaring->descriptor : std::string();
  const std::string& cand_desc =
      candidate_class != nullptr ? candidate_class->descriptor : std::string();
  const size_t base_slash = base_desc.rfind('/');
  const size_t cand_slash = cand_desc.rfind('/');
  const std::string base_pkg =
      base_slash == std::string::npos ? std::string() : base_desc.substr(0, base_slash);
  const std::string cand_pkg =
      cand_slash == std::string::npos ? std::string() : cand_desc.substr(0, cand_slash);
  return base_pkg == cand_pkg;
}

VMethod* FindImplInClass(VClass* klass, const VMethod& target) {
  for (auto& m : klass->virtual_methods) {
    if (SameSignature(m, target) && CanOverride(target, klass)) return &m;
  }
  for (auto& m : klass->direct_methods) {
    if (!m.IsStatic() && (m.access_flags & 0x2) == 0 && SameSignature(m, target) &&
        CanOverride(target, klass)) {
      return &m;
    }
  }
  return nullptr;
}
}  // namespace

VMethod* VClass::FindInterfaceImpl(VMethod* interface_method) const {
  // JVM/ART virtual dispatch first searches the receiver's class hierarchy.
  // Interface defaults are consulted only after no class implementation exists.
  // ArrayMap demonstrates why the order matters: its superclass SimpleArrayMap
  // overrides getOrDefault(), while ArrayMap also implements Map whose default
  // body calls get(). Visiting the Map interface first makes those two methods
  // call each other forever.
  for (const VClass* k = this; k != nullptr; k = k->super_class) {
    if (VMethod* impl = FindImplInClass(const_cast<VClass*>(k), *interface_method)) {
      return impl;
    }
  }
  // No class implementation: search the interface closure. This preserves
  // Java 8+ default-method dispatch (Collection.stream on HashSet etc.).
  {
    std::vector<VClass*> seen;
    std::vector<VClass*> pending;
    for (const VClass* k = this; k != nullptr; k = k->super_class) {
      for (VClass* iface : k->interfaces) {
        if (iface != nullptr &&
            std::find(seen.begin(), seen.end(), iface) == seen.end()) {
          seen.push_back(iface);
          pending.push_back(iface);
        }
      }
    }
    for (size_t i = 0; i < pending.size(); ++i) {
      VClass* iface = pending[i];
      if (iface == nullptr) continue;
      if (VMethod* impl = FindImplInClass(iface, *interface_method)) return impl;
      for (VClass* super_iface : iface->interfaces) {
        if (super_iface != nullptr &&
            std::find(seen.begin(), seen.end(), super_iface) == seen.end()) {
          seen.push_back(super_iface);
          pending.push_back(super_iface);
        }
      }
    }
  }
  // Object 方法兜底（invokeinterface 命中 j.l.Object 方法）
  return nullptr;
}

bool VClass::IsAssignableFrom(VClass* other) const {
  if (other == this) return true;
  if (other == nullptr) return false;
  if (IsInterface()) {
    for (VClass* k = other; k != nullptr; k = k->super_class) {
      if (k == this) return true;
      for (VClass* iface : k->interfaces) {
        if (iface == this || IsAssignableFrom(iface)) return true;
      }
    }
    return false;
  }
  if (is_array && other->is_array) {
    // 引用数组协变：[[I <- [[I；[Ljava/lang/Object; <- [Ljava/lang/String;
    if (component_type != nullptr && other->component_type != nullptr) {
      if (component_type->is_primitive || other->component_type->is_primitive) {
        return component_type == other->component_type;
      }
      return component_type->IsAssignableFrom(other->component_type);
    }
  }
  for (VClass* k = other; k != nullptr; k = k->super_class) {
    if (k == this) return true;
  }
  return false;
}

}  // namespace dexvm::runtime
