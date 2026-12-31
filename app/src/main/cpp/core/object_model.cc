// 对象模型辅助（docs 02 章布局语义）
#include "core/vm_types.h"
#include "core/java_jit.h"
#include <android/log.h>

#include <algorithm>
#include <string_view>

namespace nestvm::runtime {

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


std::u16string DecodeModifiedUtf8(std::string_view bytes) {
  std::u16string out;
  out.reserve(bytes.size());
  size_t i = 0;
  while (i < bytes.size()) {
    uint8_t b0 = static_cast<uint8_t>(bytes[i]);
    if (b0 < 0x80) {
      out.push_back(static_cast<char16_t>(b0));
      i++;
    } else if ((b0 & 0xE0) == 0xC0 && i + 1 < bytes.size()) {
      uint8_t b1 = static_cast<uint8_t>(bytes[i + 1]);
      uint16_t cp = static_cast<uint16_t>(((b0 & 0x1F) << 6) | (b1 & 0x3F));
      out.push_back(static_cast<char16_t>(cp));
      i += 2;
    } else if ((b0 & 0xF0) == 0xE0 && i + 2 < bytes.size()) {
      uint8_t b1 = static_cast<uint8_t>(bytes[i + 1]);
      uint8_t b2 = static_cast<uint8_t>(bytes[i + 2]);
      uint16_t cp = static_cast<uint16_t>(((b0 & 0x0F) << 12) | ((b1 & 0x3F) << 6) |
                                          (b2 & 0x3F));
      out.push_back(static_cast<char16_t>(cp));
      i += 3;
    } else if ((b0 & 0xF8) == 0xF0 && i + 3 < bytes.size()) {
      uint8_t b1 = static_cast<uint8_t>(bytes[i + 1]);
      uint8_t b2 = static_cast<uint8_t>(bytes[i + 2]);
      uint8_t b3 = static_cast<uint8_t>(bytes[i + 3]);
      uint32_t cp = ((b0 & 0x07) << 18) | ((b1 & 0x3F) << 12) | ((b2 & 0x3F) << 6) |
                    (b3 & 0x3F);
      if (cp >= 0x10000 && cp <= 0x10FFFF) {
        cp -= 0x10000;
        out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
        out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
      } else {
        out.push_back(static_cast<char16_t>(0xFFFD));
      }
      i += 4;
    } else {
      out.push_back(static_cast<char16_t>(0xFFFD));
      i++;
    }
  }
  return out;
}

bool VMethod::IsDirect() const {
  // static / private / <init> / <clinit>
  return IsStatic() || (access_flags & 0x2) != 0 || name == "<init>" || name == "<clinit>";
}

VMethod::VMethod(const VMethod& other)
    : declaring(other.declaring),
      name(other.name),
      param_types(other.param_types),
      return_type(other.return_type),
      code(other.code),
      access_flags(other.access_flags),
      method_idx(other.method_idx),
      native_data(other.native_data ? new VMethodNativeData(*other.native_data) : nullptr) {
  // 复制会连 jit_entry 一起带过来：代码缓存必须知道多了一个共享者，否则淘汰
  // 路径可能 munmap 另一方仍在用的代码块。
  JavaJitCopyCodeRecord(&other, this,
                        native_data != nullptr ? native_data->jit_entry : nullptr);
}

VMethod::VMethod(VMethod&& other) noexcept
    : declaring(other.declaring),
      name(other.name),
      param_types(std::move(other.param_types)),
      return_type(other.return_type),
      code(other.code),
      access_flags(other.access_flags),
      method_idx(other.method_idx),
      native_data(other.native_data) {
  other.native_data = nullptr;
  // native_data（连同 jit_entry）搬到了本对象：代码缓存记录改键，否则记录里的
  // 方法指针会指向已被搬空/随后析构的旧对象。
  JavaJitMoveCodeRecord(&other, this);
}

VMethod& VMethod::operator=(const VMethod& other) {
  if (this == &other) return *this;
  JavaJitForgetMethod(this);  // 本对象原有代码块退役（native_data 即将删除）
  VMethodNativeData* copied =
      other.native_data ? new VMethodNativeData(*other.native_data) : nullptr;
  delete native_data;
  native_data = copied;
  JavaJitCopyCodeRecord(&other, this,
                        native_data != nullptr ? native_data->jit_entry : nullptr);
  declaring = other.declaring;
  name = other.name;
  param_types = other.param_types;
  return_type = other.return_type;
  access_flags = other.access_flags;
  code = other.code;
  method_idx = other.method_idx;
  return *this;
}

VMethod& VMethod::operator=(VMethod&& other) noexcept {
  if (this == &other) return *this;
  JavaJitForgetMethod(this);  // 本对象原有代码块退役（native_data 即将删除）
  delete native_data;
  native_data = other.native_data;
  other.native_data = nullptr;
  JavaJitMoveCodeRecord(&other, this);
  declaring = other.declaring;
  name = other.name;
  param_types = std::move(other.param_types);
  return_type = other.return_type;
  access_flags = other.access_flags;
  code = other.code;
  method_idx = other.method_idx;
  return *this;
}

VMethod::~VMethod() {
  // 记录里的方法指针即将失效：先让代码缓存退役对应记录，之后淘汰路径不再
  // 解引用本对象（否则会踩已释放内存）。
  JavaJitForgetMethod(this);
  delete native_data;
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
  // 直接用 string_view 截包前缀比较，避免每次命中构造 4 个临时 std::string。
  const std::string_view base_desc = base.declaring->descriptor;
  const std::string_view cand_desc =
      candidate_class != nullptr ? std::string_view(candidate_class->descriptor)
                                 : std::string_view();
  const size_t base_slash = base_desc.rfind('/');
  const size_t cand_slash = cand_desc.rfind('/');
  const std::string_view base_pkg =
      base_slash == std::string_view::npos ? std::string_view()
                                           : base_desc.substr(0, base_slash);
  const std::string_view cand_pkg =
      cand_slash == std::string_view::npos ? std::string_view()
                                           : cand_desc.substr(0, cand_slash);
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
    // 闭包遍历的 seen/pending 线程局部复用容量，避免每次派发都新建两个
    // vector；clear() 后遍历顺序与原先完全一致。
    thread_local std::vector<VClass*> seen;
    thread_local std::vector<VClass*> pending;
    seen.clear();
    pending.clear();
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
    // Iterative traversal with a visited set: interface graphs loaded from
    // shared/obfuscated dex can contain duplicate or cyclic links, and deep
    // recursive walking would overflow the native stack during dispatch.
    VClass* local_stack[128];
    VClass** stack = local_stack;
    size_t cap = sizeof(local_stack) / sizeof(local_stack[0]);
    size_t n = 0;
    std::vector<VClass*> overflow;
    auto push = [&](VClass* c) {
      if (c == nullptr) return;
      for (size_t i = 0; i < n; ++i) {
        if (stack[i] == c) return;
      }
      if (n == cap) {
        // 注意：二次扩容时 stack 已指向 overflow.data()，不能用
        // overflow.assign(stack, stack + n) 对自身区间赋值（UB，扩容会
        // 使源迭代器悬空并污染元素指针，实证淘宝接口图 >256 项时崩溃在
        // 守卫页）。先拷贝进独立 vector 再 swap。
        std::vector<VClass*> next;
        next.reserve(cap * 2);
        next.insert(next.end(), stack, stack + n);
        overflow.swap(next);
        stack = overflow.data();
        cap = overflow.capacity();
      }
      stack[n++] = c;
    };
    push(other);
    while (n > 0) {
      VClass* c = stack[--n];
      if (c == this) return true;
      push(c->super_class);
      for (VClass* iface : c->interfaces) push(iface);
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

}  // namespace nestvm::runtime
