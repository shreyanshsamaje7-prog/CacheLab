"""Shared helpers for the CacheLab analysis scripts."""
from __future__ import annotations

import json
import os
import platform
import re
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
RESULTS = ROOT / "results"
FIGURES = RESULTS / "figures"


def require_binary(path: Path) -> Path:
    if not path.exists():
        if path.with_suffix(".exe").exists():
            return path.with_suffix(".exe")
        sys.exit(f"error: {path} not found - run `make all` first")
    return path


def run_capture(cmd: list[str], **kwargs) -> str:
    """Run a command, return stdout, raise with a useful message on failure."""
    proc = subprocess.run(cmd, capture_output=True, text=True, **kwargs)
    if proc.returncode != 0:
        raise RuntimeError(f"command failed ({proc.returncode}): {' '.join(cmd)}\n{proc.stderr.strip()}")
    return proc.stdout


def machine_info() -> dict:
    """Best-effort description of the machine, saved next to benchmark results."""
    info: dict = {
        "timestamp_utc": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        "platform": platform.platform(),
        "machine": platform.machine(),
        "python": platform.python_version(),
        "logical_cpus": os.cpu_count(),
    }
    if shutil.which("lscpu"):
        try:
            out = run_capture(["lscpu"])
            for key, label in [("Model name", "cpu_model"), ("L1d cache", "l1d"), ("L1i cache", "l1i"),
                               ("L2 cache", "l2"), ("L3 cache", "l3"), ("Thread(s) per core", "threads_per_core")]:
                m = re.search(rf"^{re.escape(key)}:\s*(.+)$", out, re.MULTILINE)
                if m:
                    info[label] = m.group(1).strip()
        except RuntimeError:
            pass
    elif sys.platform == "win32":
        try:
            import winreg
            key = winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, r"HARDWARE\DESCRIPTION\System\CentralProcessor\0")
            cpu_name, _ = winreg.QueryValueEx(key, "ProcessorNameString")
            info["cpu_model"] = cpu_name.strip()
        except Exception:
            info["cpu_model"] = os.environ.get("PROCESSOR_IDENTIFIER", platform.processor())

    cxx = os.environ.get("CXX", "g++")
    if shutil.which(cxx):
        try:
            info["compiler"] = run_capture([cxx, "--version"]).splitlines()[0]
        except RuntimeError:
            pass
    return info


def save_machine_info(path: Path | None = None) -> Path:
    path = path or RESULTS / "machine.json"
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(machine_info(), indent=2) + "\n")
    return path
