#!/usr/bin/env python3
"""Batch-restore legacy guest-lib sources for classes a target APK is missing.

Usage:
  python tools/compat_batch_fill.py --apk tvclaw.apk \
      --legacy-tree ../vm-legacy/runtime-libs/src/main/java \
      --legacy-uncompilable ../vm-legacy/runtime-libs/build/runtime-packaging/uncompilable.txt \
      --apply

The scanner (compat_demand_scan.py) finds classes referenced by the target but
defined by neither the target, the current guest base APK, nor C++ builtins.
This tool restores the subset that has a legacy source file and was proven
compilable by the old runtime-libs auto-skip build. Files are copied only when
the destination does not already exist, so current hand-written fixes are never
overwritten. Files skipped by the legacy build or containing only inner classes
of an existing current source are left for the member-level pass.
"""
import argparse
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import compat_demand_scan as scan  # noqa: E402


def read_skipped(path):
    if not path:
        return set()
    result = set()
    with open(path, encoding="utf-8") as handle:
        for line in handle:
            line = line.strip()
            if line and not line.startswith("#"):
                result.add(line.replace("\\", "/"))
    return result


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--apk", required=True)
    parser.add_argument("--base", default=os.path.join(
        REPO, "app", "build", "generated", "hostViewAssets", "android-base.apk"))
    parser.add_argument("--builtins", default=os.path.join(
        REPO, "app", "src", "main", "cpp", "core", "builtin_classes.def"))
    parser.add_argument("--legacy-tree", required=True,
                        help="runtime-libs/src/main/java from the legacy worktree")
    parser.add_argument("--legacy-uncompilable", default="",
                        help="legacy build's runtime-packaging/uncompilable.txt")
    parser.add_argument("--include-legacy-skipped", action="store_true",
                        help="also restore sources the legacy build skipped")
    parser.add_argument("--prefix", action="append", default=[],
                        help="Only restore classes with this dotted prefix.")
    parser.add_argument("--legacy-ref", default="6018ada")
    parser.add_argument("--out", default=os.path.join(REPO, "build", "compat-fill"))
    parser.add_argument("--apply", action="store_true")
    args = parser.parse_args()

    missing = scan.referenced_classes(args.apk) \
        - scan.defined_classes(args.apk) \
        - scan.defined_classes(args.base) \
        - scan.builtin_classes(args.builtins)
    if args.prefix:
        missing = {cls for cls in missing
                   if any(cls == prefix or cls.startswith(prefix + ".")
                          for prefix in args.prefix)}
    legacy = scan.legacy_sources(args.legacy_ref)
    skipped = read_skipped(args.legacy_uncompilable)
    root = os.path.join(REPO, "runtime-lib", "src", "main", "java")

    selected = {}
    unresolved = []
    skipped_source = []
    existing_outer = []
    for cls in sorted(missing):
        source = scan.source_for(cls, legacy)
        if not source:
            unresolved.append(cls)
            continue
        if source in skipped and not args.include_legacy_skipped:
            skipped_source.append((cls, source))
            continue
        destination = os.path.join(root, source.replace("/", os.sep))
        if os.path.exists(destination):
            existing_outer.append((cls, source))
            continue
        selected[source] = destination

    os.makedirs(args.out, exist_ok=True)
    with open(os.path.join(args.out, "batch_sources.txt"), "w",
              encoding="utf-8") as handle:
        for source in sorted(selected):
            handle.write(source + "\n")
    with open(os.path.join(args.out, "unresolved_classes.txt"), "w",
              encoding="utf-8") as handle:
        for cls in unresolved:
            handle.write(cls + "\n")

    print(f"missing classes:             {len(missing)}")
    print(f"selected source files:       {len(selected)}")
    print(f"unresolved (no legacy src):  {len(unresolved)}")
    print(f"skipped (legacy-invalid):    {len(skipped_source)}")
    print(f"existing outer sources:      {len(existing_outer)}")
    if args.apply:
        copied = 0
        for source, destination in sorted(selected.items()):
            legacy_file = os.path.join(args.legacy_tree, source.replace("/", os.sep))
            if not os.path.isfile(legacy_file):
                print(f"MISSING legacy file: {legacy_file}")
                continue
            os.makedirs(os.path.dirname(destination), exist_ok=True)
            shutil.copyfile(legacy_file, destination)
            copied += 1
        print(f"copied source files:         {copied}")
    else:
        print("dry run; pass --apply to copy files")
    print(f"report: {args.out}")


if __name__ == "__main__":
    main()
