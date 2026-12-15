#!/usr/bin/env python3
"""Find member-level conflicts for a legacy class supplement.

Loading the old runtime-libs dex after the new base APK fills missing classes,
but any class already present in the new base still wins. Legacy classes that
expect the old shape of those winning classes then fail with NoSuchMethodError.
This tool scans bytecode of the supplemental classes and reports references to
members absent from the current base, grouped by owner class. It is the
member-level companion to compat_demand_scan.py / compat_batch_fill.py.
"""
import argparse
import os
import struct
import sys
import zipfile
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "demand_report"))
from extract_android_demand import Dex, extract_code_refs  # noqa: E402
import compat_demand_scan as scan  # noqa: E402


class ClassInfo:
    __slots__ = ("descriptor", "superclass", "interfaces", "methods", "fields",
                 "class_def", "code_methods")

    def __init__(self, descriptor):
        self.descriptor = descriptor
        self.superclass = None
        self.interfaces = []
        self.methods = set()
        self.fields = set()
        self.code_methods = []
        self.class_def = None


def read_type_list(dex, off):
    result = []
    if not off:
        return result
    count = dex.u4(off)
    for i in range(count):
        result.append(dex.type_desc(dex.u2(off + 4 + 2 * i)))
    return result


def parse_class(dex, class_def_index):
    base = dex.class_defs_off + 32 * class_def_index
    (class_idx, _access, super_idx, interfaces_off, _source,
     _annotations, class_data_off, _static_values) = [
        dex.u4(base + 4 * i) for i in range(8)
    ]
    descriptor = dex.type_desc(class_idx)
    info = ClassInfo(descriptor)
    info.class_def = class_def_index
    if super_idx != 0xFFFFFFFF:
        info.superclass = dex.type_desc(super_idx)
    info.interfaces = read_type_list(dex, interfaces_off)
    if class_data_off:
        off = class_data_off
        static_fields, off = dex.uleb(off)
        instance_fields, off = dex.uleb(off)
        direct_methods, off = dex.uleb(off)
        virtual_methods, off = dex.uleb(off)
        for field_count in (static_fields, instance_fields):
            field_idx = 0
            for _ in range(field_count):
                diff, off = dex.uleb(off)
                _access, off = dex.uleb(off)
                field_idx += diff
                if field_idx >= dex.field_ids_size:
                    raise RuntimeError("field index out of range")
                _owner, field_type, field_name = dex.field_ref(field_idx)
                info.fields.add(field_name + ":" + field_type)
        for method_count in (direct_methods, virtual_methods):
            method_idx = 0
            for _ in range(method_count):
                diff, off = dex.uleb(off)
                _access, off = dex.uleb(off)
                code_off, off = dex.uleb(off)
                method_idx += diff
                if method_idx >= dex.method_ids_size:
                    raise RuntimeError("method index out of range")
                _owner, method_name, proto_idx = dex.method_ref(method_idx)
                params, ret = dex.proto_desc(proto_idx)
                signature = method_name + "(" + "".join(params) + ")" + ret
                info.methods.add(signature)
                if code_off:
                    info.code_methods.append((method_idx, code_off, signature))
    return info


def parse_apk_classes(apk):
    classes = {}
    with zipfile.ZipFile(apk) as zf:
        for name in scan.dex_names(zf):
            dex = Dex(zf.read(name), name)
            for i in range(dex.class_defs_size):
                info = parse_class(dex, i)
                classes.setdefault(info.descriptor, info)
    return classes


def method_available(classes, descriptor, signature, seen=None):
    if seen is None:
        seen = set()
    if descriptor in seen:
        return False
    seen.add(descriptor)
    info = classes.get(descriptor)
    if info is None:
        return False
    if signature in info.methods:
        return True
    if info.superclass and method_available(classes, info.superclass, signature, seen):
        return True
    for interface in info.interfaces:
        if method_available(classes, interface, signature, seen):
            return True
    return False


def field_available(classes, descriptor, signature, seen=None):
    if seen is None:
        seen = set()
    if descriptor in seen:
        return False
    seen.add(descriptor)
    info = classes.get(descriptor)
    if info is None:
        return False
    if signature in info.fields:
        return True
    if info.superclass and field_available(classes, info.superclass, signature, seen):
        return True
    for interface in info.interfaces:
        if field_available(classes, interface, signature, seen):
            return True
    return False


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--target", required=True)
    parser.add_argument("--base", default=os.path.join(
        REPO, "app", "build", "generated", "hostViewAssets", "android-base.apk"))
    parser.add_argument("--supplement", required=True)
    parser.add_argument("--out", default=os.path.join(REPO, "build", "compat-members"))
    args = parser.parse_args()

    current = parse_apk_classes(args.base)
    target = scan.defined_classes(args.target)
    print(f"current classes: {len(current)}")

    # owner descriptor -> {member key -> required_by class descriptor}
    method_gaps = defaultdict(dict)
    field_gaps = defaultdict(dict)
    object_like = {"toString()Ljava/lang/String;", "hashCode()I",
                   "equals(Ljava/lang/Object;)Z", "getClass()Ljava/lang/Class;",
                   "clone()Ljava/lang/Object;", "notify()V", "notifyAll()V",
                   "finalize()V"}
    total_refs = 0

    supplement_classes = 0
    supplement_dexes = []
    with open(args.supplement, "rb") as handle:
        raw = handle.read()
    if raw.startswith(b"dex\n"):
        supplement_dexes.append(Dex(raw, os.path.basename(args.supplement)))
    else:
        with zipfile.ZipFile(args.supplement) as zf:
            for name in scan.dex_names(zf):
                supplement_dexes.append(Dex(zf.read(name), name))
    for dex in supplement_dexes:
            for i in range(dex.class_defs_size):
                descriptor = dex.type_desc(dex.u4(dex.class_defs_off + 32 * i))
                if descriptor in current or descriptor in target:
                    continue
                supplement_classes += 1
                info = parse_class(dex, i)
                for _midx, code_off, _sig in info.code_methods:
                    _reg, _ins, _outs, _tries, _dbg, insns_size = struct.unpack_from(
                        "<4H2I", dex.data, code_off)
                    refs = {"method": set(), "field": set(), "type": set(),
                            "string": set()}
                    extract_code_refs(dex, code_off + 16, insns_size, refs)
                    for idx, _off in refs["method"]:
                        owner, mname, proto_idx = dex.method_ref(idx)
                        params, ret = dex.proto_desc(proto_idx)
                        sig = mname + "(" + "".join(params) + ")" + ret
                        total_refs += 1
                        if owner in current and not method_available(current, owner, sig):
                            if sig in object_like:
                                continue
                            method_gaps[owner][sig] = descriptor
                    for idx, _off in refs["field"]:
                        owner, ftype, fname = dex.field_ref(idx)
                        sig = fname + ":" + ftype
                        total_refs += 1
                        if owner in current and not field_available(current, owner, sig):
                            field_gaps[owner][sig] = descriptor
    print(f"supplement classes: {supplement_classes}")

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "member_gaps.tsv"), "w", encoding="utf-8") as handle:
        handle.write("kind\towner\tmember\trequired_by\n")
        for owner in sorted(method_gaps):
            for sig, requiring in sorted(method_gaps[owner].items()):
                handle.write(f"method\t{owner}\t{sig}\t{requiring}\n")
        for owner in sorted(field_gaps):
            for sig, requiring in sorted(field_gaps[owner].items()):
                handle.write(f"field\t{owner}\t{sig}\t{requiring}\n")

    print(f"method refs scanned: {total_refs}")
    print(f"current owners with method gaps: {len(method_gaps)}")
    print(f"current owners with field gaps: {len(field_gaps)}")
    print(f"method gap entries: {sum(len(v) for v in method_gaps.values())}")
    print(f"field gap entries: {sum(len(v) for v in field_gaps.values())}")
    for owner in sorted(method_gaps)[:40]:
        print(f"  {owner}: {', '.join(sorted(method_gaps[owner])[:6])}")
    print(f"report: {os.path.join(args.out, 'member_gaps.tsv')}")


if __name__ == "__main__":
    main()
