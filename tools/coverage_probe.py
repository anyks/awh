#!/usr/bin/env python3
"""Прямое покрытие по .gcno библиотеки через llvm-cov gcov (без gcovr)."""
import os
import re
import subprocess
import sys
import tempfile
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor

LINE_RE = re.compile(r"^\s*([0-9]+|#####|-):\s+(\d+):(.*)$")


def module_of(path):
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


def probe_one(job):
    gcno, root = job
    # путь исходника восстанавливается из пути .gcno: после .dir/ идёт
    # зеркальный путь src/...cpp внутри дерева сборки
    rel = gcno
    for marker in (".dir/",):
        if marker in rel:
            rel = rel.split(marker, 1)[1]
            break
    src_rel = rel[:-len(".gcno")] if rel.endswith(".gcno") else rel
    if not (src_rel.endswith(".cpp") or src_rel.endswith(".c")):
        src_rel += ".cpp"
    src_abs = os.path.join(root, src_rel)
    with tempfile.TemporaryDirectory() as td:
        try:
            out = subprocess.run(
                ["xcrun", "llvm-cov", "gcov", "-o", gcno, src_abs],
                cwd=td, capture_output=True, text=True, timeout=120)
        except Exception as exc:  # таймаут/ошибка запуска
            return (gcno, str(exc), [])
        files = []
        for name in os.listdir(td):
            if not name.endswith(".gcov"):
                continue
            path = os.path.join(td, name)
            source = None
            total = covered = 0
            uncovered = []
            with open(path, encoding="utf-8", errors="replace") as fh:
                for raw in fh:
                    if "Source:" in raw:
                        source = raw.split("Source:", 1)[1].strip()
                        continue
                    m = LINE_RE.match(raw)
                    if not m:
                        continue
                    count_s, lineno = m.group(1), int(m.group(2))
                    if count_s == "-":
                        continue
                    if count_s == "#####":
                        total += 1
                        uncovered.append(lineno)
                        continue
                    total += 1
                    try:
                        cnt = int(count_s)
                    except ValueError:
                        cnt = 0
                    if cnt > 0:
                        covered += 1
                    else:
                        uncovered.append(lineno)
            if source and total:
                files.append((source, covered, total, uncovered))
        return (gcno, None, files)


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "/Users/forman/Work/GIT/anyks/awh"
    gcov_dir = os.path.join(root, "build/CMakeFiles/awh_gcov.dir")
    gcnoc = []
    for dirpath, _, names in os.walk(gcov_dir):
        for n in names:
            if n.endswith(".gcno"):
                gcnoc.append(os.path.join(dirpath, n))
    gcnoc.sort()

    modules = defaultdict(lambda: [0, 0])
    per_file = {}
    errors = []
    with ThreadPoolExecutor(max_workers=8) as pool:
        for gcno, err, files in pool.map(probe_one, [(g, root) for g in gcnoc]):
            if err:
                errors.append((gcno, err))
            for source, covered, total, uncovered in files:
                try:
                    rel = os.path.relpath(source, root)
                except ValueError:
                    rel = source
                if rel.startswith(".."):
                    continue
                prev = per_file.get(rel)
                if prev is None:
                    per_file[rel] = [covered, total, set(uncovered)]
                else:
                    prev[0] += covered
                    prev[1] += total
                    prev[2].update(uncovered)

    for rel, (covered, total, _unc) in per_file.items():
        mod = module_of(rel)
        modules[mod][0] += covered
        modules[mod][1] += total

    print("| Модуль | Lines covered | Lines total | Lines % |")
    print("| --- | ---: | ---: | ---: |")
    for mod in sorted(modules, key=lambda m: (modules[m][0] / modules[m][1] if modules[m][1] else 1.0)):
        covered, total = modules[mod]
        pct = (100.0 * covered / total) if total else 100.0
        print(f"| {mod} | {covered} | {total} | {pct:.2f} |")

    print()
    print("Топ файлов по непокрытым строкам:")
    ranked = sorted(per_file.items(), key=lambda kv: -(kv[1][1] - kv[1][0]))
    for rel, (covered, total, _u) in ranked[:30]:
        print(f"- {total - covered} ({covered}/{total}) {rel}")

    if errors:
        print()
        print(f"Ошибок проб: {len(errors)}")
        for g, e in errors[:10]:
            print(f"- {g}: {e}")

    out_json = sys.argv[2] if len(sys.argv) > 2 else None
    if out_json:
        import json
        data = {
            "modules": {m: {"covered": v[0], "total": v[1],
                            "pct": round(100.0 * v[0] / v[1], 2) if v[1] else 100.0}
                        for m, v in modules.items()},
            "files": {rel: {"covered": v[0], "total": v[1], "uncovered_lines": sorted(v[2])}
                      for rel, v in per_file.items()},
        }
        with open(out_json, "w", encoding="utf-8") as fh:
            json.dump(data, fh, ensure_ascii=False)


if __name__ == "__main__":
    main()
