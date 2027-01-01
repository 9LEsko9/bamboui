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

"""Run the identical-scene framework benchmarks for all competitors.

Every framework app and every script lives in this repository. Results are
written as one JSON per framework/scene plus a manifest with the exact commands
and framework commits.
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
HARNESS = Path(__file__).resolve().parent
FRAMEWORKS = ("egui", "iced", "rune", "gpui", "freya", "blood")
SCENES = ("random", "deep")


def git_head(repo: Path) -> str:
    try:
        return subprocess.run(
            ["git", "-C", str(repo), "rev-parse", "HEAD"],
            capture_output=True, text=True, check=True,
        ).stdout.strip()
    except Exception:
        return ""


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, required=True,
                    help="results directory (one JSON per run)")
    ap.add_argument("--frameworks", default=",".join(FRAMEWORKS),
                    help="comma-separated competitors (default: all)")
    ap.add_argument("--scenes", default=",".join(SCENES),
                    help="comma-separated scenes (default: random,deep)")
    ap.add_argument("--root", type=Path, default=ROOT.parent,
                    help="directory containing sibling framework checkouts")
    ap.add_argument("--display", default=os.environ.get("DISPLAY", ":1"))
    ap.add_argument("--startup-runs", type=int, default=5)
    ap.add_argument("--skip-existing", action="store_true")
    args = ap.parse_args()

    frameworks = [f.strip() for f in args.frameworks.split(",") if f.strip()]
    scenes = [s.strip() for s in args.scenes.split(",") if s.strip()]
    for name in frameworks:
        if name not in FRAMEWORKS:
            raise SystemExit(f"unknown framework: {name}")
    for name in scenes:
        if name not in SCENES:
            raise SystemExit(f"unknown scene: {name}")

    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=True)
    manifest = {
        "started": time.strftime("%Y-%m-%dT%H:%M:%S"),
        "display": args.display,
        "root_layout": "sibling framework checkouts (<root>/<framework>)",
        "frameworks": frameworks,
        "scenes": scenes,
        "bamboui_commit": git_head(ROOT),
        "framework_commits": {fw: git_head(args.root / fw) for fw in frameworks},
        "runs": [],
    }
    failures = 0
    for scene in scenes:
        for fw in frameworks:
            result = out / f"{fw}_{scene}_results.json"
            log_dir = ROOT / "build" / "bench" / "frameworks" / "logs" / f"{fw}_{scene}"
            cmd = [
                sys.executable, str(HARNESS / "bench_framework.py"),
                "--framework", fw,
                "--scene", scene,
                "--framework-repo", str(args.root / fw),
                "--display", args.display,
                "--startup-runs", str(args.startup_runs),
                "--out", str(result),
                "--log-dir", str(log_dir),
            ]
            entry = {
                "framework": fw,
                "scene": scene,
                "command": ["benchmarks/harness/bench_framework.py",
                            "--framework", fw, "--scene", scene,
                            "--startup-runs", str(args.startup_runs)],
                "output": result.name,
                "log_dir": str(log_dir.relative_to(ROOT)),
                "status": "running",
            }
            manifest["runs"].append(entry)
            if args.skip_existing and result.exists():
                entry["status"] = "skipped"
                print(f"== skip {fw} {scene} (exists) ==", flush=True)
                continue
            print(f"== run {fw} {scene} ==", flush=True)
            t0 = time.perf_counter()
            proc = subprocess.run(cmd)
            entry["seconds"] = round(time.perf_counter() - t0, 1)
            entry["exit_code"] = proc.returncode
            if proc.returncode == 0 and result.exists():
                entry["status"] = "ok"
            else:
                entry["status"] = "failed"
                failures += 1
                print(f"!! {fw} {scene} failed (exit {proc.returncode})", flush=True)
    manifest["finished"] = time.strftime("%Y-%m-%dT%H:%M:%S")
    manifest["failures"] = failures
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"manifest: {out / 'manifest.json'} (failures={failures})")
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
