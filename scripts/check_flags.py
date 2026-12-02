#!/usr/bin/env python3
"""Check and print ChampSim compile-time flags, knobs, and cache geometry."""

import argparse
import os
import re
import shlex
import subprocess
import sys
from pathlib import Path


# (macro_name, location_hint, description)
FLAG_GROUPS = [
    (
        "Bypass & Hierarchy Flags",
        [
            ("L1D_BYPASS", "inc/cache.h", "Enable L1D zero-reuse bypass (Oracle / Bimodal)"),
            ("L2_BYPASS", "inc/champsim.h", "Enable L2 bypass hook (also check L2C_BYPASS_KNOB)"),
            ("LLC_BYPASS", "inc/champsim.h", "Allow LLC replacement policy to return LLC_WAY bypass"),
            ("DRC_BYPASS", "inc/champsim.h", "Enable DRAM cache bypass macro"),
            ("REMOVE_LLC", "inc/champsim.h", "Remove LLC (1: L2 connects directly to DRAM)"),
            ("define_remove_llc", "inc/champsim.h", "Alias for REMOVE_LLC"),
        ],
    ),
    (
        "Perfect / Ideal Simulation Flags",
        [
            ("PERFECT_BTB", "inc/champsim.h", "Ideal BTB (no BTB misses)"),
            ("PERFECT_L1D", "inc/champsim.h", "Ideal L1D (all accesses hit)"),
            ("PRACTICAL_PERFECT_L1D", "inc/champsim.h", "Practical perfect L1D (hits + outer traffic)"),
            ("PERFECT_L2C", "inc/champsim.h", "Ideal L2C (all accesses hit)"),
            ("PRACTICAL_PERFECT_L2C", "inc/champsim.h", "Practical perfect L2C (hits + outer traffic)"),
            ("PERFECT_L2C_DATA", "src/cache.cc", "Ideal L2C data accesses"),
        ],
    ),
    (
        "Prefetcher & Feature Knobs",
        [
            ("berti_on", "inc/champsim.h", "Berti prefetcher hook (1=on, 0=off)"),
            ("sms_on", "inc/champsim.h", "SMS prefetcher hook (1=on, 0=off)"),
            ("PUSH_DTLB_PB", "inc/champsim.h", "DTLB prefetch buffer"),
            ("INS_PAGE_TABLE_WALKER", "inc/champsim.h", "Instruction page table walker"),
            ("PUSH_PREFETCHES_FROM_L2_TO_L1", "src/cache.cc", "Push L2 prefetches into L1 PQ"),
            ("CHECK_DATA_HIT_ON_STLB_HIT", "src/cache.cc", "Check data hit on STLB hit"),
            ("STLB_HINT_TO_L2_PREF", "src/cache.cc", "Send STLB hints to L2 prefetcher"),
            ("NOTIFY_L1D_OF_DTLB_EVICTION", "src/cache.cc", "Notify L1D on DTLB eviction"),
            ("NO_TRANSLATION_PENALTY_FOR_PREFETCHES", "src/cache.cc", "Skip STLB penalty for same-page L1D prefetches"),
            ("PREFETCH_CRITICALITY_MODE", "EXTRA_CFLAGS", "Optional prefetch criticality experiment flag"),
        ],
    ),
    (
        "Debug & Profiling Flags",
        [
            ("LINE_REUSE_PROFILE", "inc/cache.h", "L1D cache line reuse & lifecycle continuity profiler"),
            ("DRAM_ROW_MISS_PROOF", "inc/champsim.h", "DRAM RQ row-buffer miss attribution & interleaving profiler"),
            ("SANITY_CHECK", "inc/champsim.h", "Runtime sanity assertions"),
            ("DEBUG_PRINT", "inc/champsim.h", "Verbose debug logging (DP macro)"),
            ("PRINT_QUEUE_TRACE", "inc/champsim.h", "Trace specific instruction through queues"),
            ("CAPTURE_DYNAMIC_ENERGY_PROFILE", "src/main.cc", "Periodic dynamic energy profiling"),
            ("NO_CRC2_COMPILE", "inc/champsim.h", "Disable CRC2 compilation compatibility mode"),
        ],
    ),
]


def strip_c_comments(text: str) -> str:
    """Remove C/C++ /* ... */ and // ... comments while preserving string literals."""
    pattern = re.compile(
        r'//.*?$|/\*.*?\*/|\'(?:\\.|[^\\\'])*\'|"(?:\\.|[^\\"])*"',
        re.DOTALL | re.MULTILINE,
    )
    return pattern.sub(
        lambda m: "" if m.group(0).startswith(("/", "/*")) else m.group(0),
        text,
    )


def get_header_macros(inc_dir: Path, extra_cflags: str) -> dict[str, str]:
    """Use g++ preprocessor to extract active macro definitions from ChampSim headers."""
    snippet = '\n'.join(
        [
            '#include "champsim.h"',
            '#include "instruction.h"',
            '#include "cache.h"',
            '#include "ooo_cpu.h"',
        ]
    )
    cmd = ["g++", "-std=c++11", f"-I{inc_dir}", "-E", "-dM", "-x", "c++", "-"]
    if extra_cflags.strip():
        cmd = cmd[:-3] + shlex.split(extra_cflags) + cmd[-3:]

    proc = subprocess.run(cmd, input=snippet, text=True, capture_output=True)
    if proc.returncode != 0:
        raise RuntimeError(f"g++ preprocessor failed:\n{proc.stderr.strip()}")

    macros: dict[str, str] = {}
    for line in proc.stdout.splitlines():
        if not line.startswith("#define "):
            continue
        rest = line[len("#define ") :]
        parts = rest.split(None, 1)
        name = parts[0]
        value = parts[1].strip() if len(parts) > 1 else ""
        # Strip inline C comments if any remained
        macros[name] = value
    return macros


def get_source_defines(file_path: Path) -> dict[str, str]:
    """Extract active top-level #define directives from a .cc file after stripping comments."""
    if not file_path.is_file():
        return {}
    cleaned = strip_c_comments(file_path.read_text(errors="replace"))
    defines: dict[str, str] = {}
    for line in cleaned.splitlines():
        m = re.match(r"^\s*#define\s+([A-Za-z_][A-Za-z0-9_]*)(?:\s+(.*?))?\s*$", line)
        if m:
            defines[m.group(1)] = (m.group(2) or "").strip()
    return defines


def get_l2c_bypass_knob(cache_cc: Path) -> str | None:
    """Read uint8_t L2C_BYPASS_KNOB initialization value from src/cache.cc."""
    if not cache_cc.is_file():
        return None
    cleaned = strip_c_comments(cache_cc.read_text(errors="replace"))
    m = re.search(r"\bL2C_BYPASS_KNOB\s*=\s*([^;]+);", cleaned)
    return m.group(1).strip() if m else None


def eval_int_macro(expr: str, macros: dict[str, str], depth: int = 0) -> int | None:
    """Safely evaluate simple integer preprocessor expressions like 'NUM_CPUS*4096'."""
    if depth > 8 or not expr:
        return None
    # Expand known macro identifiers inside expr
    tokens = re.findall(r"[A-Za-z_][A-Za-z0-9_]*|\d+|<<|>>|[+\-*/()%()]", expr)
    expanded_parts = []
    for tok in tokens:
        if re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", tok):
            if tok in macros:
                sub = eval_int_macro(macros[tok], macros, depth + 1)
                if sub is None:
                    return None
                expanded_parts.append(str(sub))
            else:
                return None
        elif tok == "/":
            expanded_parts.append("//")
        else:
            expanded_parts.append(tok)
    safe_expr = " ".join(expanded_parts)
    if not re.fullmatch(r"[\d\s+\-*/%()<>]+", safe_expr):
        return None
    try:
        return int(eval(safe_expr, {"__builtins__": {}}, {}))
    except Exception:
        return None


def classify_flag(name: str, macros: dict[str, str]) -> tuple[str, str]:
    """Return (status_tag, display_value) for a macro name."""
    if name not in macros:
        return "NOT SET", "-"
    raw_val = macros[name]
    if raw_val == "":
        return "SET", "(defined)"
    int_val = eval_int_macro(raw_val, macros)
    if int_val == 0:
        return "OFF (0)", raw_val
    return "SET", raw_val


def format_size_kb(sets: int | None, ways: int | None, block_size: int | None) -> str:
    if sets is None or ways is None or block_size is None:
        return "?"
    kb = (sets * ways * block_size) / 1024
    if kb >= 1024:
        return f"{kb / 1024:g} MB ({kb:g} KB)"
    return f"{kb:g} KB"


def main() -> int:
    parser = argparse.ArgumentParser(description="Check ChampSim compile-time flags and cache config.")
    parser.add_argument(
        "--repo",
        type=Path,
        default=Path(__file__).resolve().parent.parent,
        help="Path to ChampSim repository root (default: parent of scripts/)",
    )
    parser.add_argument(
        "--extra-cflags",
        default=os.environ.get("EXTRA_CFLAGS", ""),
        help="Extra compiler flags (default: $EXTRA_CFLAGS)",
    )
    parser.add_argument(
        "--no-color",
        action="store_true",
        help="Disable ANSI colors in terminal output",
    )
    args = parser.parse_args()

    repo = args.repo.resolve()
    inc_dir = repo / "inc"
    cache_cc = repo / "src" / "cache.cc"
    main_cc = repo / "src" / "main.cc"

    if not inc_dir.is_dir():
        print(f"Error: include directory not found: {inc_dir}", file=sys.stderr)
        return 1

    use_color = sys.stdout.isatty() and not args.no_color
    GREEN = "\033[92m" if use_color else ""
    YELLOW = "\033[93m" if use_color else ""
    DIM = "\033[90m" if use_color else ""
    BOLD = "\033[1m" if use_color else ""
    RESET = "\033[0m" if use_color else ""

    header_macros = get_header_macros(inc_dir, args.extra_cflags)
    src_macros = {**get_source_defines(cache_cc), **get_source_defines(main_cc)}
    all_macros = {**src_macros, **header_macros}

    print(f"{BOLD}ChampSim Flag & Configuration Check{RESET} ({repo})")
    if args.extra_cflags.strip():
        print(f"EXTRA_CFLAGS: {args.extra_cflags.strip()}")
    print("=" * 86)

    for group_name, flags in FLAG_GROUPS:
        print(f"\n{BOLD}[{group_name}]{RESET}")
        for name, loc, desc in flags:
            status, val = classify_flag(name, all_macros)
            if status == "SET":
                tag = f"{GREEN}[  SET  ]{RESET}"
            elif status == "OFF (0)":
                tag = f"{YELLOW}[OFF (0)]{RESET}"
            else:
                tag = f"{DIM}[NOT SET]{RESET}"
            val_str = f"= {val}" if status != "NOT SET" and val != "(defined)" else (val if status == "SET" else "")
            print(f"  {tag} {name:<38} {val_str:<12} {DIM}({loc}) {desc}{RESET}")

    # Extra source/runtime checks
    l2_knob = get_l2c_bypass_knob(cache_cc)
    print(f"\n{BOLD}[Additional Source & Runtime Knobs]{RESET}")
    knob_desc = {
        "0": "0 (Disabled)",
        "1": "1 (Bypass Instructions)",
        "2": "2 (Bypass Data)",
        "3": "3 (Bypass All)",
    }.get(l2_knob or "", l2_knob or "unknown")
    print(f"  L2C_BYPASS_KNOB (src/cache.cc)      : {knob_desc}")
    print(
        f"  DISABLE_ORACLE_BYPASS (env)         : "
        f"{os.environ.get('DISABLE_ORACLE_BYPASS', '(unset -> enabled if L1D_BYPASS is set)')}"
    )
    print(
        f"  ORACLE_BYPASS_FILE (env)            : "
        f"{os.environ.get('ORACLE_BYPASS_FILE', '(unset -> default trace lookup)')}"
    )

    # Geometry snapshot
    block_sz = eval_int_macro("BLOCK_SIZE", all_macros)
    l1d_set = eval_int_macro("L1D_SET", all_macros)
    l1d_way = eval_int_macro("L1D_WAY", all_macros)
    l1d_lat = eval_int_macro("L1D_LATENCY", all_macros)
    l2c_set = eval_int_macro("L2C_SET", all_macros)
    l2c_way = eval_int_macro("L2C_WAY", all_macros)
    l2c_lat = eval_int_macro("L2C_LATENCY", all_macros)
    llc_set = eval_int_macro("LLC_SET", all_macros)
    llc_way = eval_int_macro("LLC_WAY", all_macros)
    llc_lat = eval_int_macro("LLC_LATENCY", all_macros)
    cpus = eval_int_macro("NUM_CPUS", all_macros)
    rob = eval_int_macro("ROB_SIZE", all_macros)

    print(f"\n{BOLD}[Core & Cache Geometry Snapshot]{RESET}")
    print(f"  NUM_CPUS = {cpus}, ROB_SIZE = {rob}, BLOCK_SIZE = {block_sz} B")
    print(
        f"  L1D : {l1d_set} sets x {l1d_way} ways = {format_size_kb(l1d_set, l1d_way, block_sz)}, "
        f"Latency = {l1d_lat} cycles"
    )
    print(
        f"  L2C : {l2c_set} sets x {l2c_way} ways = {format_size_kb(l2c_set, l2c_way, block_sz)}, "
        f"Latency = {l2c_lat} cycles"
    )
    llc_status = (
        "(BYPASSED/REMOVED via REMOVE_LLC)"
        if classify_flag("REMOVE_LLC", all_macros)[0] == "SET"
        or classify_flag("define_remove_llc", all_macros)[0] == "SET"
        else "(Active)"
    )
    print(
        f"  LLC : {llc_set} sets x {llc_way} ways = {format_size_kb(llc_set, llc_way, block_sz)}, "
        f"Latency = {llc_lat} cycles {llc_status}"
    )
    print()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
