#!/usr/bin/env python3
"""Scan a guest APK for classes missing from the guest lib.

The scanner mirrors the runtime's class supply rule after host borrowing was
disabled: types come from the target APK, the guest base APK, or C++ builtins.
Everything else that the target references is a compatibility gap.

For each missing class it also looks up whether a source exists in the legacy
`runtime-libs` tree at the supplied git reference. That makes it possible to
batch-restore real implementations instead of writing stubs one at a time.
"""
import argparse
import os
import re
import subprocess
import sys
import zipfile
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, os.path.join(HERE, "demand_report"))
from extract_android_demand import Dex  # noqa: E402

DEX_NAME = re.compile(r"classes\d*\.dex")
BUILTIN_RE = re.compile(r'NESTVM_(?:CORE|FRAMEWORK)_BUILTIN_CLASS\("L([^"]+);"\)')


def normalize(desc):
    if desc.startswith("L") and desc.endswith(";"):
        return desc[1:-1].replace("/", ".")
    return None


def dex_names(zip_file):
    return sorted((n for n in zip_file.namelist() if DEX_NAME.fullmatch(n)),
                  key=lambda n: (len(n), n))


def defined_classes(apk):
    classes = set()
    with zipfile.ZipFile(apk) as zf:
        for name in dex_names(zf):
            dex = Dex(zf.read(name), name)
            for i in range(dex.class_defs_size):
                base = dex.class_defs_off + 32 * i
                class_idx = dex.u4(base)
                cls = normalize(dex.type_desc(class_idx))
                if cls:
                    classes.add(cls)
    return classes


def referenced_classes(apk):
    refs = set()
    with zipfile.ZipFile(apk) as zf:
        for name in dex_names(zf):
            dex = Dex(zf.read(name), name)
            for i in range(dex.type_ids_size):
                cls = normalize(dex.type_desc(i))
                if cls:
                    refs.add(cls)
    return refs


def builtin_classes(manifest):
    result = set()
    with open(manifest, encoding="utf-8") as handle:
        for line in handle:
            match = BUILTIN_RE.search(line)
            if match:
                result.add(match.group(1).replace("/", "."))
    return result


def legacy_sources(ref):
    listing = subprocess.check_output(
        ["git", "-C", REPO, "ls-tree", "-r", "--name-only", ref,
         "runtime-libs/src/main/java"],
        text=True,
    ).splitlines()
    prefix = "runtime-libs/src/main/java/"
    result = {}
    for path in listing:
        if not path.endswith(".java") or not path.startswith(prefix):
            continue
        rel = path[len(prefix):]
        cls = rel[:-5].replace("/", ".")
        result[cls] = rel
    return result


def source_for(cls, legacy):
    if cls in legacy:
        return legacy[cls]
    # An inner class is normally declared in its outer class's source file.
    outer = cls
    while "$" in outer:
        outer = outer.rsplit("$", 1)[0]
        if outer in legacy:
            return legacy[outer]
    return ""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", required=True)
    parser.add_argument("--base", default=os.path.join(
        REPO, "app", "build", "generated", "hostViewAssets", "android-base.apk"))
    parser.add_argument("--builtins", default=os.path.join(
        REPO, "app", "src", "main", "cpp", "core", "builtin_classes.def"))
    parser.add_argument("--legacy-ref", default="6018ada")
    parser.add_argument("--out", default=os.path.join(REPO, "build", "compat-demand"))
    parser.add_argument("--no-legacy", action="store_true")
    parser.add_argument("--prefix", action="append", default=[],
                        help="Only report classes with this dotted prefix.")
    args = parser.parse_args()

    target_defs = defined_classes(args.apk)
    base_defs = defined_classes(args.base)
    builtins = builtin_classes(args.builtins)
    refs = referenced_classes(args.apk)
    missing = refs - target_defs - base_defs - builtins

    if args.prefix:
        missing = {c for c in missing if any(c == p or c.startswith(p + ".")
                                             for p in args.prefix)}

    legacy = {} if args.no_legacy else legacy_sources(args.legacy_ref)
    os.makedirs(args.out, exist_ok=True)
    rows = []
    for cls in sorted(missing):
        package = cls.rsplit(".", 1)[0] if "." in cls else ""
        source = source_for(cls, legacy) if legacy else ""
        rows.append((cls, package, source))

    tsv = os.path.join(args.out, "missing_classes.tsv")
    with open(tsv, "w", encoding="utf-8", newline="") as handle:
        handle.write("class\tpackage\tlegacy_source\n")
        for cls, package, source in rows:
            handle.write(f"{cls}\t{package}\t{source or '-'}\n")

    packages = Counter(package for _, package, _ in rows)
    have_source = sum(1 for _, _, source in rows if source)
    print(f"target definitions: {len(target_defs)}")
    print(f"base definitions:   {len(base_defs)}")
    print(f"builtin classes:    {len(builtins)}")
    print(f"referenced classes: {len(refs)}")
    print(f"missing classes:    {len(rows)}")
    if legacy:
        print(f"legacy sources:     {have_source}/{len(rows)}")
    print("--- missing by package ---")
    for package, count in packages.most_common():
        print(f"{count:4d}  {package}")
    print(f"report: {tsv}")


if __name__ == "__main__":
    main()
