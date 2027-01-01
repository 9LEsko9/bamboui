#!/usr/bin/env python3
# Copyright 2026 BamboUI Contributors
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.
#
# SPDX-License-Identifier: Apache-2.0

"""Copy the versioned competitor benchmark examples into upstream checkouts.

Source snapshots live in benchmarks/competitors/<framework>/ and are committed
to this repository. This script only installs them into an upstream checkout so
the apps can be built; pass --root to point at the directory containing the
cloned frameworks (default: sibling of this repository).
"""
from __future__ import annotations

import argparse
import shutil
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
COMPETITORS = ROOT / "benchmarks" / "competitors"
FRAMEWORKS = ("egui", "iced", "rune", "gpui", "freya", "blood")
SCENES = ("random_bench", "deep_tree_bench")


def copy_examples(framework: str, repo: Path) -> None:
    src_root = COMPETITORS / framework
    if framework in ("egui", "iced", "rune"):
        for scene in SCENES:
            src = src_root / "examples" / scene
            dst = repo / "examples" / scene
            shutil.copytree(src, dst, dirs_exist_ok=True)
        return
    if framework == "freya":
        for scene in SCENES:
            src = src_root / "examples" / f"{scene}.rs"
            dst = repo / "examples" / f"{scene}.rs"
            dst.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(src, dst)
        return
    if framework == "blood":
        # Blood workspace globs pkg/**; install the two packages there so the
        # upstream workspace.blood needs no edits.
        mapping = {
            "random_bench": "bench_blood_random_bench",
            "deep_tree_bench": "bench_blood_deep_tree_bench",
        }
        for scene, pkg_name in mapping.items():
            dst = repo / "pkg" / pkg_name
            dst.mkdir(parents=True, exist_ok=True)
            for name in ("package.blood", "main.blood"):
                shutil.copy2(src_root / "examples" / scene / name, dst / name)
        return
    if framework == "gpui":
        dst = repo / "crates" / "gpui" / "examples"
        dst.mkdir(parents=True, exist_ok=True)
        for scene in SCENES:
            shutil.copy2(src_root / "crates" / "gpui" / "examples" / f"{scene}.rs",
                         dst / f"{scene}.rs")
        add_gpui_examples(repo / "crates" / "gpui" / "Cargo.toml")
        return
    raise SystemExit(f"unknown framework: {framework}")


def add_gpui_examples(cargo_toml: Path) -> None:
    text = cargo_toml.read_text()
    missing = [scene for scene in SCENES
               if f'name = "{scene}"' not in text]
    if not missing:
        return
    block = "".join(
        f'[[example]]\nname = "{scene}"\npath = "examples/{scene}.rs"\n\n'
        for scene in missing
    )
    marker = 'name = "hello_world"\npath = "examples/hello_world.rs"\n\n'
    if marker in text:
        text = text.replace(marker, marker + block, 1)
    else:
        text = text.rstrip() + "\n\n" + block
    cargo_toml.write_text(text)
    print(f"updated {cargo_toml} ({', '.join(missing)})")


def main() -> None:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--framework", action="append", choices=FRAMEWORKS,
                    help="framework to install (repeatable; default: all)")
    ap.add_argument("--root", type=Path, default=ROOT.parent,
                    help="directory containing the framework checkouts")
    args = ap.parse_args()
    frameworks = args.framework or list(FRAMEWORKS)
    for fw in frameworks:
        repo = (args.root / fw).resolve()
        if not repo.exists():
            print(f"skip {fw}: {repo} not found")
            continue
        copy_examples(fw, repo)
        print(f"installed {fw} examples into {repo}")


if __name__ == "__main__":
    main()
