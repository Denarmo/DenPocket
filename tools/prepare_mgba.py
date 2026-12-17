#!/usr/bin/env python3
"""Prepare DenPocket/build-deps/mgba from fulldex's widescreen mGBA + gba-ds performance patches."""
from __future__ import annotations

import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC_MGBA = ROOT.parent / "fulldex" / "build-deps" / "mgba"
PATCH_DIR = ROOT.parent / "gba-ds" / "third_party" / "mgba-patches"
DST_MGBA = ROOT / "build-deps" / "mgba"


def apply_patch(mgba_dir: pathlib.Path, patch_path: pathlib.Path) -> None:
    # Dry-run check first so repeated runs stay idempotent.
    chk = subprocess.run(
        ["git", "apply", "--check", str(patch_path)],
        cwd=mgba_dir,
        capture_output=True,
        text=True,
    )
    if chk.returncode == 0:
        subprocess.run(["git", "apply", str(patch_path)], cwd=mgba_dir, check=True)
        print(f"Applied {patch_path.name}")
        return

    rev = subprocess.run(
        ["git", "apply", "--reverse", "--check", str(patch_path)],
        cwd=mgba_dir,
        capture_output=True,
        text=True,
    )
    if rev.returncode == 0:
        print(f"Already applied {patch_path.name}")
        return

    # Fallback: try --3way if context drifted slightly around CMakeLists.txt
    three = subprocess.run(
        ["git", "apply", "--check", "--reject", "--whitespace=nowarn", str(patch_path)],
        cwd=mgba_dir,
        capture_output=True,
        text=True,
    )
    if three.returncode != 0:
        raise RuntimeError(
            f"Patch {patch_path.name} failed cleanly:\n{chk.stderr}\n{three.stderr}"
        )
    subprocess.run(
        ["git", "apply", "--whitespace=nowarn", str(patch_path)],
        cwd=mgba_dir,
        check=True,
    )
    print(f"Applied (nowarn) {patch_path.name}")


def main() -> int:
    if not (SRC_MGBA / "include" / "mgba" / "internal" / "gba" / "video.h").is_file():
        print(f"ERROR: fulldex mGBA source not found at {SRC_MGBA}", file=sys.stderr)
        return 1
    series = PATCH_DIR / "series"
    if not series.is_file():
        print(f"ERROR: gba-ds patch series not found at {series}", file=sys.stderr)
        return 1

    if DST_MGBA.exists():
        print(f"Removing existing {DST_MGBA}")
        shutil.rmtree(DST_MGBA)

    print(f"Copying {SRC_MGBA} -> {DST_MGBA}")
    DST_MGBA.parent.mkdir(parents=True, exist_ok=True)
    shutil.copytree(
        SRC_MGBA,
        DST_MGBA,
        ignore=shutil.ignore_patterns(".git", "build*", "*.log"),
    )

    for line in series.read_text(encoding="utf-8").splitlines():
        name = line.strip()
        if not name or name.startswith("#"):
            continue
        apply_patch(DST_MGBA, PATCH_DIR / name)

    # Bypass mGBA's epoxy fatal_error when building GBADS_LIBRARY without Qt/SDL GL frontends
    cm_path = DST_MGBA / "CMakeLists.txt"
    cm = cm_path.read_text(encoding="utf-8")
    old_epoxy = "(LIBMGBA_ONLY OR SKIP_LIBRARY OR USE_EPOXY)"
    new_epoxy = "(LIBMGBA_ONLY OR SKIP_LIBRARY OR USE_EPOXY OR GBADS_LIBRARY)"
    if old_epoxy in cm:
        cm = cm.replace(old_epoxy, new_epoxy)
    # Remove any hard error on HAVE_EPOXY missing when GBADS_LIBRARY is set
    cm_path.write_text(cm, encoding="utf-8", newline="\n")

    print(f"Prepared patched mGBA at {DST_MGBA}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
