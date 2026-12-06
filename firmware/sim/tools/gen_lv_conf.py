#!/usr/bin/env python3
"""Generate firmware/sim/lv_conf.h from a board's LVGL configuration.

Source of CONFIG_LV_* values, in order of preference:
  1. build/<board>/sdkconfig, if the board has been built on this machine (exact).
  2. LVGL's own Kconfig evaluated with kconfiglib, with the board's sdkconfig.defaults files
     applied the way build.sh layers them. Same result as idf.py for every CONFIG_LV_* the
     defaults set; other components' Kconfig (BSP, LVGL adapter) can't `select` LV options here.

Then sim/sdkconfig.sim is applied on top (host-only changes: pthread OS, SDL driver).

CONFIG_LV_* -> LV_*: the CONFIG values are written as an sdkconfig.h-style header and run
through LVGL's own lv_conf_internal.h with the C preprocessor (LV_CONF_SKIP +
LV_CONF_KCONFIG_EXTERNAL_INCLUDE, the path the ESP build takes). Every resolved LV_* option is
written to lv_conf.h, so the sim sees the same values the firmware does.

The --check board is generated the same way and any LV_* difference is printed.

Needs kconfiglib (only when no build/<board>/sdkconfig exists). Use a throwaway venv:
  python3 -m venv build/sim/venv && build/sim/venv/bin/pip install kconfiglib
  build/sim/venv/bin/python sim/tools/gen_lv_conf.py
"""

import argparse
import os
import re
import subprocess
import sys
import tempfile

FW = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
SIM = os.path.join(FW, "sim")


def board_defaults(board, net):
    return [
        os.path.join(FW, "sdkconfig.defaults"),
        os.path.join(FW, "boards", board, f"sdkconfig.defaults.{net}"),
        os.path.join(FW, "boards", board, "sdkconfig.defaults"),
    ]


def config_from_kconfig(lvgl, files):
    """CONFIG_LV_* (and LVGL_*) values as an sdkconfig.h would define them: {name: c_value}."""
    try:
        import kconfiglib
    except ImportError:
        sys.exit("kconfiglib not found. See the header of this script for a throwaway venv.")
    kconf = kconfiglib.Kconfig(os.path.join(lvgl, "Kconfig"), warn=False)
    for i, path in enumerate(files):
        # Defaults files hold every component's options; only LVGL's are known here.
        lines = [l for l in open(path) if re.match(r"\s*(#\s*)?CONFIG_LV", l)]
        with tempfile.NamedTemporaryFile("w", suffix=".defaults", delete=False) as tmp:
            tmp.writelines(lines)
        try:
            kconf.load_config(tmp.name, replace=(i == 0))
        finally:
            os.unlink(tmp.name)
    out = {}
    for sym in kconf.unique_defined_syms:
        # config_string is what an sdkconfig gets: empty when inactive, "# ... is not set" for n.
        cs = sym.config_string.strip()
        if not cs or cs.startswith("#"):
            continue
        val = cs.split("=", 1)[1]
        out[sym.name] = "1" if val == "y" else val
    return out


def config_from_sdkconfig(path):
    out = {}
    for line in open(path):
        m = re.match(r"CONFIG_((?:LV_|LVGL_)\w+)=(.*)", line.strip())
        if not m:
            continue
        name, val = m.groups()
        out[name] = "1" if val == "y" else val
    return out


def apply_overrides(cfg, lvgl, base_files, sim_file, from_sdkconfig):
    """Host overrides. With kconfiglib, re-evaluate so choices/dependencies stay consistent."""
    if not from_sdkconfig:
        return config_from_kconfig(lvgl, base_files + [sim_file])
    # Real sdkconfig: patch textually (choices in sdkconfig.sim replace their group).
    for line in open(sim_file):
        m = re.match(r"\s*CONFIG_(LV_\w+)=(.*)", line)
        if not m:
            continue
        name, val = m.groups()
        if name.startswith("LV_OS_"):
            for k in [k for k in cfg if k.startswith("LV_OS_")]:
                del cfg[k]
        cfg[name] = "1" if val == "y" else val
    return cfg


def resolve_lv(lvgl, cfg):
    """Run lv_conf_internal.h over the CONFIG header; return ordered [(LV_NAME, value)]."""
    internal = os.path.join(lvgl, "src", "lv_conf_internal.h")
    names = []
    for m in re.finditer(r"^\s*#ifndef\s+(LV_\w+)\s*\n\s*#if(?:def)?\s+.*?(?:CONFIG_|LV_KCONFIG_PRESENT)",
                         open(internal).read(), re.M):
        if m.group(1) not in names:
            names.append(m.group(1))
    with tempfile.TemporaryDirectory() as tmp:
        hdr = os.path.join(tmp, "sim_kconfig.h")
        with open(hdr, "w") as f:
            for k, v in sorted(cfg.items()):
                f.write(f"#define CONFIG_{k} {v}\n")
        src = os.path.join(tmp, "probe.c")
        with open(src, "w") as f:
            f.write('#include "lv_conf_internal.h"\n')
        cmd = ["cc", "-E", "-dM", "-DLV_CONF_SKIP", f'-DLV_CONF_KCONFIG_EXTERNAL_INCLUDE="{hdr}"',
               "-I", os.path.join(lvgl, "src"), "-I", lvgl, src]
        res = subprocess.run(cmd, capture_output=True, text=True)
        if res.returncode:
            sys.exit("preprocessor failed:\n" + res.stderr)
        defined = set()
        for line in res.stdout.splitlines():
            m = re.match(r"#define (LV_\w+)(?:\s|$)", line)
            if m:
                defined.add(m.group(1))
        names = [n for n in names if n in defined]
        # -dM gives bodies unexpanded (LV_COLOR_DEPTH -> CONFIG_LV_COLOR_DEPTH): expand each one
        # so lv_conf.h stands alone without the CONFIG header.
        with open(src, "w") as f:
            f.write('#include "lv_conf_internal.h"\n')
            for i, n in enumerate(names):
                f.write(f"@@@{i}@@@ {n} @@@END@@@\n")
        res = subprocess.run([c for c in cmd if c != "-dM"], capture_output=True, text=True)
        if res.returncode:
            sys.exit("preprocessor failed:\n" + res.stderr)
    values = {int(i): v for i, v in re.findall(r"@@@(\d+)@@@ ?(.*?) ?@@@END@@@", res.stdout)}
    return [(n, values[i].strip()) for i, n in enumerate(names)]


def generate(board, net, lvgl, prefer_sdkconfig=True):
    sdkconfig = os.path.join(FW, "build", board, "sdkconfig")
    files = board_defaults(board, net)
    sim_file = os.path.join(SIM, "sdkconfig.sim")
    if prefer_sdkconfig and os.path.exists(sdkconfig):
        source = os.path.relpath(sdkconfig, FW)
        cfg = config_from_sdkconfig(sdkconfig)
        cfg = apply_overrides(cfg, lvgl, files, sim_file, True)
    else:
        source = "LVGL Kconfig + " + ", ".join(os.path.relpath(f, FW) for f in files)
        cfg = apply_overrides(None, lvgl, files, sim_file, False)
    return source, resolve_lv(lvgl, cfg)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--board", default="c6_round")
    ap.add_argument("--check", default="c5_waveshare", help="board to compare against ('' to skip)")
    ap.add_argument("--net", default="thread")
    ap.add_argument("--lvgl", default=os.path.join(FW, "build", "sim", "_deps", "lvgl-src"),
                    help="LVGL v9.5.0 source (fetched by the sim's CMake configure)")
    ap.add_argument("--out", default=os.path.join(SIM, "lv_conf.h"))
    a = ap.parse_args()

    if not os.path.exists(os.path.join(a.lvgl, "Kconfig")):
        sys.exit(f"No LVGL source at {a.lvgl}. Configure the sim first: "
                 "cmake -S sim -B build/sim")
    ver = re.search(r"LVGL v([\d.]+)", open(os.path.join(a.lvgl, "Kconfig")).read())
    if not ver or ver.group(1) != "9.5.0":
        sys.exit(f"LVGL at {a.lvgl} is not v9.5.0")

    source, opts = generate(a.board, a.net, a.lvgl)

    if a.check:
        _, other = generate(a.check, a.net, a.lvgl)
        mine, theirs = dict(opts), dict(other)
        diff = [(k, mine.get(k), theirs.get(k)) for k in sorted(set(mine) | set(theirs))
                if mine.get(k) != theirs.get(k)]
        if diff:
            print(f"LV_* differences {a.board} vs {a.check}:")
            for k, x, y in diff:
                print(f"  {k}: {x} vs {y}")
        else:
            print(f"{a.board} and {a.check}: identical LV_* settings")

    with open(a.out, "w") as f:
        f.write("/* Generated by sim/tools/gen_lv_conf.py: do not edit. Rerun it when the board's\n"
                f" * LVGL config changes.\n * Board: {a.board}. Source: {source}\n"
                " * Host overrides: sim/sdkconfig.sim. */\n"
                "#ifndef LV_CONF_H\n#define LV_CONF_H\n\n")
        for name, val in opts:
            f.write(f"#define {name} {val}\n".replace(" \n", "\n"))
        f.write("\n#endif /* LV_CONF_H */\n")
    print(f"wrote {os.path.relpath(a.out, FW)} ({len(opts)} options) from {source}")


if __name__ == "__main__":
    main()
