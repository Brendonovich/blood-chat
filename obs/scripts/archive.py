#!/usr/bin/env python3
"""Build one Blood package against the pinned macOS UI host."""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
REV = "8575dd9acb021f1af55cb6f0637362e851ce24da"
SDK = ["image", "abi", "color", "gpu", "motion", "ui", "ui.authority", "ui.doc",
       "ui.handoff", "ui.render_plan", "ui.tokens"]
# Only replace simple, pinned first-party Dep records. Never drop unrelated grants.
DEP = re.compile(r'\bDep\s*\{\s*name:\s*"([^"]+)"\s*,\s*source:\s*\.Git\s*\{([^{}]*)\}([^{}]*)\}')


def localize(match):
    name, source, flags = match.groups()
    if name not in SDK + ["ui.app"]:
        return match[0]
    fields = dict(re.findall(r'(\w+):\s*"([^"]+)"', source))
    if fields != {"url": "https://github.com/anomalyco/blood.git", "rev": REV,
                  "path": "pkg/" + name.replace(".", "/")}:
        raise SystemExit(f"{name}: expected Blood {REV} at its standard package path")
    flags = re.sub(r',\s*allow_callbacks:\s*\[\s*"blood_ui_live_relayout_cb"\s*\]', '', flags)
    return f'Dep {{ name: "{name}"{flags} }}'


def copy_member(src, dst):
    # The compiler reads the whole directory, including nested source/native files.
    shutil.copytree(src, dst, ignore=shutil.ignore_patterns(".build", ".git", ".blood", ".toolchain"))
    manifest = dst / "package.blood"
    text = DEP.sub(localize, manifest.read_text(encoding="utf-8"))
    manifest.write_text(text, encoding="utf-8")
    return text


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--workspace", type=Path, required=True, help="directory containing workspace.blood")
    p.add_argument("--package", required=True, help="Blood package name to export")
    p.add_argument("--out", type=Path, required=True, help="output directory for dock.h and libdock library")
    p.add_argument("--target", default="macos-arm64", help="Blood build target")
    p.add_argument("--kind", choices=["staticlib", "cdylib"], default="staticlib", help="library kind")
    p.add_argument("--member", action="append", help="workspace-relative package directory (repeat for dependency closure)")
    p.add_argument("--source", type=Path, action="append", default=[], help="additional .blood file or source tree relative to workspace")
    args = p.parse_args()
    workspace = args.workspace.resolve()
    out = args.out.resolve()
    blood = Path(os.getenv("BLOOD", ROOT.parent / "blood-chat/.toolchain/bin/blood")).resolve()
    src = Path(os.getenv("BLOOD_SRC", ROOT.parent.parent / "anomalyco/blood")).resolve()
    config = (workspace / "workspace.blood").read_text(encoding="utf-8")
    # Ignore line comments without treating the // inside URLs as comments.
    config = re.sub(r'"[^"\n]*"|//[^\n]*', lambda m: "" if m[0].startswith("//") else m[0], config)
    members = re.search(r'\bmembers:\s*\[([^\]]*)\]', config)
    if not members:
        p.error("expected workspace.blood with a literal members array")
    paths = args.member or re.findall(r'"([^"]+)"', members[1])
    if not paths or any(Path(d).is_absolute() or ".." in Path(d).parts or
                        "*" in d or d in ("", ".") for d in paths):
        p.error("use --member for each concrete package directory inside the workspace")
    out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="dock-stage-", dir=out) as tmp:
        stage = Path(tmp)
        entry = None
        sdk = list(SDK)
        for d in paths:
            member = (workspace / d).resolve()
            if member == workspace or workspace not in member.parents or member in stage.parents:
                p.error(f"invalid member or output inside member: {d}")
            manifest = copy_member(member, stage / d)
            if re.search(r'\bname:\s*"ui\.app"', manifest) and "ui.app" not in sdk:
                sdk.append("ui.app")
            if re.search(r'\bPackage\s*\{\s*name:\s*"' + re.escape(args.package) + '"', manifest):
                entry = stage / d
        if not entry:
            p.error(f"no member with Package name {args.package}")
        for path in args.source:
            extra = (workspace / path).resolve()
            files = extra.rglob("*.blood") if extra.is_dir() else [extra]
            for f in files:
                if f.suffix != ".blood" or f.name in ("package.blood", "workspace.blood"):
                    p.error(f"expected source files only: {f}")
                dest = entry / (f.relative_to(extra) if extra.is_dir() else f.name)
                if dest.exists():
                    p.error(f"duplicate source: {dest}")
                dest.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(f, dest)

        # A static archive cannot carry Apple's framework flags. Keep ui's C/ObjC
        # sources and move its frameworks to the final link in plugin.cmake.
        archive = stage / "sdk.tar"
        subprocess.run(["git", "-C", src, "archive", "-o", archive, REV,
                        "pkg/image", "pkg/abi", "pkg/color", "pkg/gpu", "pkg/motion", "pkg/ui"], check=True)
        sdk_root = stage / "_sdk"
        sdk_root.mkdir()
        subprocess.run(["tar", "xf", archive, "-C", sdk_root], check=True)
        ui = sdk_root / "pkg/ui/package.blood"
        ui.write_text(re.sub(r"(?m)^\s*frameworks:\s*\[[^\]]*\]", "", ui.read_text(encoding="utf-8")), encoding="utf-8")
        paths += ["_sdk/pkg/" + name.replace(".", "/") for name in sdk]
        config = config[:members.start()] + "members: " + json.dumps(paths) + config[members.end():]
        (stage / "workspace.blood").write_text(config, encoding="utf-8")
        if args.kind == "staticlib":
            out_name = "libdock.a"
        elif args.target.startswith("windows"):
            out_name = "libdock.dll"
        else:
            out_name = "libdock.dylib"
        subprocess.run([blood, "build", args.package, "--emit", args.kind, "--target",
                        args.target, "--emit-header", stage / "dock.h", "-o", stage / out_name],
                       cwd=stage, check=True)
        for name in (out_name, "dock.h"):
            os.replace(stage / name, out / name)
        print(f"Built {args.package}: {out}/{out_name} + dock.h")


if __name__ == "__main__":
    main()
