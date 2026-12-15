#!/usr/bin/env python3
"""Scan the target APK for member references missing from the guest lib.

Class-level coverage is not enough: a target can call a method that does not
exist on a class already supplied by the lib. This scanner resolves every
method/field reference in the target APK against the current base APK plus an
optional JDK overlay (legacy runtime.dex with a java/javax/sun/jdk prefix
filter) and reports the member gaps.

Inherited members are resolved through the class's superclass/interface chain.
An unresolved chain reaching a builtin class is treated as unknown to avoid
reporting Object methods as gaps.
"""
import argparse
import os
import sys
import zipfile
from collections import defaultdict

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, "demand_report"))
from extract_android_demand import Dex  # noqa: E402
import compat_member_scan as member  # noqa: E402
import compat_demand_scan as scan  # noqa: E402

OVERLAY_PREFIXES = ("Ljava/", "Ljavax/", "Lsun/", "Ljdk/")
OBJECT_METHODS = {"toString", "hashCode", "equals", "getClass", "clone",
                  "notify", "notifyAll", "wait", "finalize"}
BUILTIN_METHODS = OBJECT_METHODS | {
    "getMessage", "getLocalizedMessage", "getCause", "getStackTrace",
    "printStackTrace", "fillInStackTrace", "initCause", "addSuppressed",
    "getSuppressed", "setStackTrace", "name", "ordinal", "compareTo",
    "getDeclaringClass", "valueOf", "values", "intValue", "longValue",
    "floatValue", "doubleValue", "byteValue", "shortValue", "charValue",
    "booleanValue",
}


def parse_dex_classes(read_dex):
    classes = {}
    for dex in read_dex:
        for i in range(dex.class_defs_size):
            info = member.parse_class(dex, i)
            classes.setdefault(info.descriptor, info)
    return classes


def parse_overlay(path):
    classes = {}
    if not path:
        return classes
    raw = open(path, "rb").read()
    if raw.startswith(b"dex\n"):
        dexes = [Dex(raw, os.path.basename(path))]
    else:
        with zipfile.ZipFile(path) as zf:
            dexes = [Dex(zf.read(name), name) for name in scan.dex_names(zf)]
    for dex in dexes:
        for i in range(dex.class_defs_size):
            info = member.parse_class(dex, i)
            if info.descriptor.startswith(OVERLAY_PREFIXES):
                classes[info.descriptor] = info
    return classes


def read_target_refs(apk):
    method_refs = set()
    field_refs = set()
    with zipfile.ZipFile(apk) as zf:
        for name in scan.dex_names(zf):
            dex = Dex(zf.read(name), name)
            for i in range(dex.method_ids_size):
                owner, mname, proto_idx = dex.method_ref(i)
                params, ret = dex.proto_desc(proto_idx)
                sig = mname + "(" + "".join(params) + ")" + ret
                method_refs.add((owner, sig))
            for i in range(dex.field_ids_size):
                owner, ftype, fname = dex.field_ref(i)
                field_refs.add((owner, fname + ":" + ftype))
    return method_refs, field_refs


def resolve_method(classes, owner, signature):
    """Return (found, chain_complete)."""
    seen = set()

    def walk(desc):
        if desc in seen:
            return False, True
        seen.add(desc)
        info = classes.get(desc)
        if info is None:
            return False, False
        if signature in info.methods:
            return True, True
        complete = True
        if info.superclass:
            found, complete = walk(info.superclass)
            if found:
                return True, True
        for interface in info.interfaces:
            found, child_complete = walk(interface)
            if found:
                return True, True
            complete = complete and child_complete
        return False, complete

    return walk(owner)


def resolve_field(classes, owner, signature):
    seen = set()

    def walk(desc):
        if desc in seen:
            return False, True
        seen.add(desc)
        info = classes.get(desc)
        if info is None:
            return False, False
        if signature in info.fields:
            return True, True
        complete = True
        if info.superclass:
            found, complete = walk(info.superclass)
            if found:
                return True, True
        for interface in info.interfaces:
            found, child_complete = walk(interface)
            if found:
                return True, True
            complete = complete and child_complete
        return False, complete

    return walk(owner)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--target", required=True)
    parser.add_argument("--base", default=os.path.join(
        REPO, "app", "build", "generated", "hostViewAssets", "android-base.apk"))
    parser.add_argument("--builtins", default=os.path.join(
        REPO, "app", "src", "main", "cpp", "core", "builtin_classes.def"))
    parser.add_argument("--overlay", default="",
                        help="legacy runtime.dex supplied as a JDK-only overlay")
    parser.add_argument("--out", default=os.path.join(REPO, "build", "compat-target-members"))
    args = parser.parse_args()

    target_defs = scan.defined_classes(args.target)
    target_descs = {"L" + name.replace(".", "/") + ";" for name in target_defs}
    with zipfile.ZipFile(args.base) as zf:
        base_dexes = [Dex(zf.read(name), name) for name in scan.dex_names(zf)]
    classes = parse_dex_classes(base_dexes)
    overlay = parse_overlay(args.overlay)
    classes.update(overlay)
    builtin_names = scan.builtin_classes(args.builtins)
    builtin_descs = {"L" + name.replace(".", "/") + ";" for name in builtin_names}

    method_refs, field_refs = read_target_refs(args.target)
    method_gaps = defaultdict(int)
    field_gaps = defaultdict(int)
    unresolved_classes = set()
    unknowns = 0

    for owner, sig in method_refs:
        if owner in target_descs or not owner.startswith("L"):
            continue
        if owner in builtin_descs:
            continue
        if owner not in classes:
            unresolved_classes.add(owner)
            continue
        found, complete = resolve_method(classes, owner, sig)
        if found:
            continue
        name = sig.split("(", 1)[0]
        if name in OBJECT_METHODS:
            continue
        if name in BUILTIN_METHODS:
            if not complete:
                unknowns += 1
            continue
        method_gaps[(owner, sig)] += 1
        if not complete:
            unknowns += 1

    for owner, sig in field_refs:
        if owner in target_descs or not owner.startswith("L"):
            continue
        if owner in builtin_descs:
            continue
        if owner not in classes:
            unresolved_classes.add(owner)
            continue
        found, complete = resolve_field(classes, owner, sig)
        if found:
            continue
        if complete:
            field_gaps[(owner, sig)] += 1
        else:
            unknowns += 1

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "target_member_gaps.tsv"), "w",
              encoding="utf-8") as handle:
        handle.write("kind\towner\tmember\trefs\n")
        for (owner, sig), count in sorted(method_gaps.items()):
            handle.write(f"method\t{owner}\t{sig}\t{count}\n")
        for (owner, sig), count in sorted(field_gaps.items()):
            handle.write(f"field\t{owner}\t{sig}\t{count}\n")

    print(f"target classes: {len(target_defs)}")
    print(f"resolved class map: {len(classes)} (+ {len(overlay)} overlay)")
    print(f"method refs: {len(method_refs)}  missing entries: {len(method_gaps)}")
    print(f"field refs:  {len(field_refs)}  missing entries: {len(field_gaps)}")
    print(f"incomplete chains (skipped): {unknowns}")
    print(f"unresolved owner classes: {len(unresolved_classes)}")
    owners = defaultdict(int)
    for owner, _sig in method_gaps:
        owners[owner] += 1
    for owner, count in sorted(owners.items(), key=lambda item: -item[1])[:30]:
        print(f"  {count:4d}  {owner}")
    print(f"report: {os.path.join(args.out, 'target_member_gaps.tsv')}")


if __name__ == "__main__":
    main()
