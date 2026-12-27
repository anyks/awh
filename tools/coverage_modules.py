#!/usr/bin/env python3
"""Агрегат покрытия gcovr по модулям src/ и include/ из coverage-full.json.

Режим --fail-under N: код выхода 1, если любой модуль src/* (кроме
исключённых префиксов --exclude-prefix) ниже N процентов по строкам.
Режим --baseline FILE: код выхода 1, если модуль src/* ниже своего
процента из baseline-файла (ratchet: покрытие не должно падать).
"""
import json
import sys
from collections import defaultdict


def module_of(path):
    """Модуль по пути файла: первый каталог после src/ или include/."""
    parts = path.replace("\\", "/").split("/")
    for anchor in ("src", "include"):
        if anchor in parts:
            i = parts.index(anchor)
            rest = parts[i + 1:]
            if not rest:
                return anchor
            if len(rest) > 2 and rest[0] == "net" and rest[1] == "backend":
                return f"{anchor}/net/backend/{rest[2]}"
            return f"{anchor}/{rest[0]}"
    return "other"


def main():
    args = sys.argv[1:]
    fail_under = None
    baseline = None
    excludes = []
    positional = []
    i = 0
    while i < len(args):
        if args[i] == "--fail-under" and i + 1 < len(args):
            fail_under = float(args[i + 1])
            i += 2
        elif args[i] == "--baseline" and i + 1 < len(args):
            baseline = args[i + 1]
            i += 2
        elif args[i] == "--exclude-prefix" and i + 1 < len(args):
            excludes.append(args[i + 1])
            i += 2
        else:
            positional.append(args[i])
            i += 1
    src = positional[0] if positional else "coverage-full.json"
    out_json = positional[1] if len(positional) > 1 else None
    with open(src, encoding="utf-8") as fh:
        data = json.load(fh)

    modules = defaultdict(lambda: [0, 0])  # name -> [covered, total]
    files = []  # (uncovered, path, covered, total)
    for entry in data.get("files", []):
        path = entry.get("file", "")
        total = 0
        covered = 0
        for line in entry.get("lines", []):
            if "count" not in line:
                continue
            total += 1
            if line["count"] > 0:
                covered += 1
        if total == 0:
            continue
        mod = module_of(path)
        modules[mod][0] += covered
        modules[mod][1] += total
        files.append((total - covered, path, covered, total))

    print("| Модуль | Lines covered | Lines total | Lines % |")
    print("| --- | ---: | ---: | ---: |")
    result = {}
    for mod in sorted(modules, key=lambda m: (modules[m][0] / modules[m][1] if modules[m][1] else 1.0)):
        covered, total = modules[mod]
        pct = (100.0 * covered / total) if total else 100.0
        result[mod] = {"covered": covered, "total": total, "pct": round(pct, 2)}
        print(f"| {mod} | {covered} | {total} | {pct:.2f} |")

    files.sort(reverse=True)
    print()
    print("Топ файлов по непокрытым строкам:")
    for uncovered, path, covered, total in files[:25]:
        print(f"- {uncovered} ({covered}/{total}) {path}")

    if out_json:
        with open(out_json, "w", encoding="utf-8") as fh:
            json.dump(result, fh, ensure_ascii=False, indent=1, sort_keys=True)

    if fail_under is not None:
        failed = []
        for mod in sorted(result):
            if not mod.startswith("src/"):
                continue
            if any(mod.startswith(prefix) for prefix in excludes):
                continue
            if result[mod]["pct"] < fail_under:
                failed.append((mod, result[mod]["pct"]))
        if failed:
            print(f"FAIL: модули ниже {fail_under}%:", file=sys.stderr)
            for mod, pct in failed:
                print(f"  {mod}: {pct:.2f}%", file=sys.stderr)
            sys.exit(1)
        print(f"OK: все модули src/* не ниже {fail_under}%")

    if baseline is not None:
        with open(baseline, encoding="utf-8") as fh:
            floor = json.load(fh)
        failed = []
        for mod in sorted(floor):
            if mod not in result:
                print(f"baseline module missing in report: {mod}", file=sys.stderr)
                failed.append((mod, 0.0))
                continue
            if result[mod]["pct"] < float(floor[mod]):
                failed.append((mod, result[mod]["pct"]))
        if failed:
            print("FAIL: модули ниже baseline:", file=sys.stderr)
            for mod, pct in failed:
                print(f"  {mod}: {pct:.2f}% (baseline {floor[mod]})", file=sys.stderr)
            sys.exit(1)
        print("OK: все модули src/* не ниже baseline")


if __name__ == "__main__":
    main()
