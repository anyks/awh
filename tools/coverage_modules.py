#!/usr/bin/env python3
"""Агрегат покрытия gcovr по модулям src/ и include/ из coverage-full.json."""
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
    src = sys.argv[1] if len(sys.argv) > 1 else "coverage-full.json"
    out_json = sys.argv[2] if len(sys.argv) > 2 else None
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


if __name__ == "__main__":
    main()
