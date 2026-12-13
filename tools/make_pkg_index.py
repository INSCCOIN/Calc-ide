#!/usr/bin/env python3
"""Build pkg/index.txt from the package folders, for `pkg` on the PicoCalc.

Each folder pkg/NAME/ is one package. Its pkg.txt gives:
    version: 1.0
    desc: one line about it
    run: main.c          (optional: compiled to /bin/NAME.cbc on install)
    needs: other-pkg     (optional: installed first)
    data: events.txt     (optional: files the user edits; kept on upgrade and remove)
    needs-fw: 1.2        (optional: the oldest CalcIDE firmware it works with)
    remove: cron remove-tag x  (optional: a command run before it is removed)
Every other file in the folder (and its subfolders) is part of the package.

    tools/make_pkg_index.py           write pkg/index.txt
    tools/make_pkg_index.py --check   fail if pkg/index.txt is out of date
"""
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "pkg")
NAME = re.compile(r"^[A-Za-z0-9_-]{1,31}$")


def build():
    out = ["# CalcIDE package index - made by tools/make_pkg_index.py, do not edit",
           "# one block per package; pkg/NAME/ holds its files", ""]
    errors = []
    for name in sorted(os.listdir(ROOT)):
        d = os.path.join(ROOT, name)
        if not os.path.isdir(d):
            continue
        if not NAME.match(name):
            errors.append(f"{name}: bad package name (letters, digits, - and _ only)")
            continue
        meta = {}
        mf = os.path.join(d, "pkg.txt")
        if not os.path.exists(mf):
            errors.append(f"{name}: no pkg.txt")
            continue
        for line in open(mf, encoding="utf-8"):
            if ":" in line and not line.startswith("#"):
                k, v = line.split(":", 1)
                meta[k.strip()] = v.strip()
        files = []
        for base, dirs, names in os.walk(d):
            dirs.sort()
            for n in sorted(names):
                rel = os.path.relpath(os.path.join(base, n), d).replace(os.sep, "/")
                if rel == "pkg.txt":
                    continue
                if " " in rel or len(rel) > 47:
                    errors.append(f"{name}/{rel}: file names need no spaces and under 48 characters")
                files.append(rel)
        if len(files) > 24:
            errors.append(f"{name}: more than 24 files")
        if meta.get("run") and meta["run"] not in files:
            errors.append(f"{name}: run: {meta['run']} is not in the folder")
        if "version" not in meta:
            errors.append(f"{name}: pkg.txt has no version")
        out.append(f"name: {name}")
        out.append(f"version: {meta.get('version', '0')}")
        out.append(f"desc: {meta.get('desc', '')[:79]}")
        out.append("files: " + " ".join(files))
        if meta.get("run"):
            out.append(f"run: {meta['run']}")
        if meta.get("needs"):
            out.append(f"needs: {meta['needs']}")
        if meta.get("data"):
            for f in meta["data"].replace(",", " ").split():
                if f not in files:
                    errors.append(f"{name}: data: {f} is not in the folder")
            out.append(f"data: {meta['data']}")
        if meta.get("needs-fw"):
            out.append(f"needs-fw: {meta['needs-fw']}")
        if meta.get("remove"):
            out.append(f"remove: {meta['remove']}")
        out.append("")
    return "\n".join(out), errors


def main():
    text, errors = build()
    for e in errors:
        print("error:", e, file=sys.stderr)
    if errors:
        return 1
    path = os.path.join(ROOT, "index.txt")
    if "--check" in sys.argv:
        old = open(path, encoding="utf-8").read() if os.path.exists(path) else ""
        if old != text:
            print("pkg/index.txt is out of date: run tools/make_pkg_index.py", file=sys.stderr)
            return 1
        return 0
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print(f"wrote {path}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
