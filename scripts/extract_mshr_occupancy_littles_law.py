#!/usr/bin/env python3
"""
Extract and Calculate MSHR Occupancy for L1D, L2C, and LLC using Little's Law and ChampSim stats.

Little's Law: L = lambda * W
- L: Average MSHR Occupancy (Concurrency / Number of active requests in MSHR)
- lambda: Arrival Rate (Misses per cycle)
  - lambda_total: Load Misses / Total Simulation Cycles
  - lambda_active: Load Misses / Active Miss Cycles (cycles where MSHR has pending misses)
- W: Average Time in System (Average Load Miss Latency in cycles)

Output Structure:
- Each results folder is written to its own separate Excel worksheet.
- In each sheet, L1D, L2C, and LLC data are organized together in columns side-by-side with a 2-level header.
"""

import argparse
import os
import re
from collections import defaultdict
from pathlib import Path

try:
    from openpyxl import Workbook
    from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
    from openpyxl.utils import get_column_letter
except ImportError:
    raise SystemExit(
        "The 'openpyxl' library is required. Install it using: pip install openpyxl"
    )

SCRIPT_DIR = Path(__file__).resolve().parent
PROJECT_ROOT = SCRIPT_DIR.parent
DEFAULT_RESULTS_DIR = PROJECT_ROOT / "results_bingo/cache_seni_test1"
DEFAULT_OUTPUT_FILE = PROJECT_ROOT / "Excel_Output/Cache_sensi_test2" / "MSHR_Occupancy_Littles_Law.xlsx"

CACHES = ("L1D", "L2C", "LLC")

CACHE_COLORS = {
    "BASE": "1F497D",  # Dark Blue for execution info
    "L1D": "2E75B6",   # Blue
    "L2C": "385723",   # Green
    "LLC": "833C0C",   # Rust / Orange-Brown
}

CPU_CYCLE_PATTERN = re.compile(
    r"CPU\s+(\d+)\s+cumulative IPC:\s+([0-9.]+)\s+instructions:\s+(\d+)\s+cycles:\s+(\d+)"
)


def natural_sort_key(value):
    return [
        int(part) if part.isdigit() else part.lower()
        for part in re.split(r"(\d+)", str(value))
    ]


def make_unique_sheet_name(folder_name, used_names):
    """Convert folder path/name into a valid, unique Excel worksheet name (<= 31 chars)."""
    # Replace path separators so nested folders remain recognizable
    clean_name = folder_name.replace(os.sep, "_").replace("/", "_")
    # Remove characters forbidden by Excel
    clean_name = re.sub(r'[:\\/*?\[\]]', "_", clean_name).strip("_")

    if not clean_name:
        clean_name = "Root"

    clean_name = clean_name[:31]
    sheet_name = clean_name
    counter = 1

    while sheet_name in used_names:
        suffix = f"_{counter}"
        sheet_name = clean_name[: 31 - len(suffix)] + suffix
        counter += 1

    used_names.add(sheet_name)
    return sheet_name


def parse_simulation_file(filepath):
    """
    Parses a single ChampSim log file.
    Reads only the trailing 2MB to optimize parsing on large trace logs.
    """
    try:
        filepath = Path(filepath)
        file_size = filepath.stat().st_size
        with open(filepath, "r", errors="ignore") as f:
            if file_size > 2 * 1024 * 1024:
                f.seek(file_size - 2 * 1024 * 1024)
                f.readline()  # discard potential partial line
            content = f.read()
    except Exception as e:
        print(f"Warning: Could not read {filepath}: {e}")
        return None

    cpu_matches = CPU_CYCLE_PATTERN.findall(content)
    if not cpu_matches:
        return None

    cpu_data = {}
    for match in cpu_matches:
        cpu_id = int(match[0])
        ipc = float(match[1])
        instructions = int(match[2])
        cycles = int(match[3])
        cpu_data[cpu_id] = {
            "instructions": instructions,
            "cycles": cycles,
            "ipc": ipc,
            "caches": {},
        }

    for c in CACHES:
        pat = re.compile(
            rf"{c}\s+AVERAGE MISS LATENCY:\s+([0-9.nan-]+)\s+cycles\s+AVERAGE LOAD MISS LATENCY:\s+([0-9.nan-]+)\s+cycles\s+Load Miss\s+(\d+)\s*\n\s*"
            rf"{c}\s+Average MSHR (?:Load )?Occupancy:\s+([0-9.nan-]+)\s*\n\s*"
            rf"MSHR Load Occupancy:\s+(\d+)\s+/\s+(\d+)",
            re.MULTILINE,
        )

        matches = pat.findall(content)
        for i, match in enumerate(matches):
            cpu_id = i if i in cpu_data else 0
            if cpu_id not in cpu_data:
                continue

            def parse_float(val):
                try:
                    return float(val) if val != "-nan" else 0.0
                except (ValueError, TypeError):
                    return 0.0

            avg_all_lat = parse_float(match[0])
            avg_load_lat = parse_float(match[1])
            load_misses = int(match[2])
            sim_mshr_occ = parse_float(match[3])
            accum_occ = int(match[4])
            active_cycles = int(match[5])

            cycles = cpu_data[cpu_id]["cycles"]
            instructions = cpu_data[cpu_id]["instructions"]

            # Little's Law Calculations: L = lambda * W
            lambda_total = (load_misses / cycles) if cycles > 0 else 0.0
            littles_law_L_total = lambda_total * avg_load_lat

            lambda_active = (load_misses / active_cycles) if active_cycles > 0 else 0.0
            littles_law_L_active = lambda_active * avg_load_lat

            load_mpki = (load_misses / instructions * 1000.0) if instructions > 0 else 0.0

            cpu_data[cpu_id]["caches"][c] = {
                "load_misses": load_misses,
                "avg_load_miss_latency": avg_load_lat,
                "avg_all_miss_latency": avg_all_lat,
                "active_miss_cycles": active_cycles,
                "accumulated_mshr_occupancy": accum_occ,
                "simulated_mshr_occupancy": sim_mshr_occ,
                "lambda_total": lambda_total,
                "lambda_active": lambda_active,
                "littles_law_L_total": littles_law_L_total,
                "littles_law_L_active": littles_law_L_active,
                "load_mpki": load_mpki,
            }

    return cpu_data


def style_cell(cell, fill_color, font_size=10, bold=False, font_color="FFFFFF", align="center"):
    cell.fill = PatternFill(start_color=fill_color, end_color=fill_color, fill_type="solid")
    cell.font = Font(name="Calibri", size=font_size, bold=bold, color=font_color)
    cell.alignment = Alignment(horizontal=align, vertical="center", wrap_text=True)


def auto_fit_columns(ws, min_width=11):
    for col in ws.columns:
        col_letter = get_column_letter(col[0].column)
        max_len = 0
        for cell in col:
            val = str(cell.value or "")
            if "\n" in val:
                val = max(val.split("\n"), key=len)
            max_len = max(max_len, len(val))
        ws.column_dimensions[col_letter].width = max(max_len + 3, min_width)


def write_cache_sheet(ws, records, thin_border):
    """
    Writes records to a worksheet with a 2-level header:
    - Level 1: Category super-headers (Execution Info, L1D, L2C, LLC)
    - Level 2: Specific metric column headers
    """
    ws.views.sheetView[0].showGridLines = True

    # Row 1: Super Headers
    # Base cols: A to E (1 to 5)
    # L1D cols:  F to N (6 to 14, 9 cols)
    # L2C cols:  O to W (15 to 23, 9 cols)
    # LLC cols:  X to AF (24 to 32, 9 cols)
    super_headers = [
        (1, 5, "General Execution Info", CACHE_COLORS["BASE"]),
        (6, 14, "L1D Cache (Little's Law & MSHR)", CACHE_COLORS["L1D"]),
        (15, 23, "L2C Cache (Little's Law & MSHR)", CACHE_COLORS["L2C"]),
        (24, 32, "LLC Cache (Little's Law & MSHR)", CACHE_COLORS["LLC"]),
    ]

    for start_c, end_c, title, color in super_headers:
        ws.merge_cells(start_row=1, start_column=start_c, end_row=1, end_column=end_c)
        top_cell = ws.cell(row=1, column=start_c, value=title)
        style_cell(top_cell, fill_color=color, font_size=11, bold=True, font_color="FFFFFF")
        # Apply border and style across merged range
        for c in range(start_c, end_c + 1):
            cell = ws.cell(row=1, column=c)
            cell.border = thin_border
            if c != start_c:
                cell.fill = PatternFill(start_color=color, end_color=color, fill_type="solid")

    # Row 2: Sub-headers
    sub_headers = ["Benchmark / Trace", "CPU", "Instructions", "Cycles", "IPC"]
    sub_colors = [CACHE_COLORS["BASE"]] * 5

    cache_metrics = [
        "Load Misses",
        "Load MPKI",
        "Avg Latency W (cyc)",
        "Arrival lambda_tot",
        "Little's L_tot",
        "Active Cycles",
        "Arrival lambda_act",
        "Little's L_act",
        "Sim MSHR Occ",
    ]

    for c in CACHES:
        sub_headers.extend(cache_metrics)
        sub_colors.extend([CACHE_COLORS[c]] * len(cache_metrics))

    ws.append(sub_headers)
    for col_idx, (header_text, color) in enumerate(zip(sub_headers, sub_colors), start=1):
        cell = ws.cell(row=2, column=col_idx)
        # Slightly lighter shade for row 2
        style_cell(cell, fill_color=color, font_size=10, bold=True, font_color="FFFFFF")
        cell.border = thin_border

    # Data Rows
    for rec in records:
        bmark = rec["benchmark"]
        cpu = rec["cpu"]
        instr = rec["instructions"]
        cycles = rec["cycles"]
        ipc = rec["ipc"]
        c_stats = rec["caches"]

        row = [bmark, cpu, instr, cycles, ipc]
        for c in CACHES:
            cd = c_stats.get(c, {})
            row.extend([
                cd.get("load_misses", 0),
                cd.get("load_mpki", 0.0),
                cd.get("avg_load_miss_latency", 0.0),
                cd.get("lambda_total", 0.0),
                cd.get("littles_law_L_total", 0.0),
                cd.get("active_miss_cycles", 0),
                cd.get("lambda_active", 0.0),
                cd.get("littles_law_L_active", 0.0),
                cd.get("simulated_mshr_occupancy", 0.0),
            ])
        ws.append(row)

    # Format Data Rows
    ws.freeze_panes = "A3"
    auto_fit_columns(ws)

    for row in ws.iter_rows(min_row=3, max_row=ws.max_row):
        for cell in row:
            cell.border = thin_border
            if isinstance(cell.value, float):
                cell.number_format = "0.0000"
            elif isinstance(cell.value, int) and cell.column != 2:
                cell.number_format = "#,##0"


def write_summary_sheet(ws, folder_records, thin_border):
    """
    Writes the main Summary sheet at the start:
    - Col A: Benchmark / Trace
    - For each directory: 3 columns (L1D, L2C, LLC Average MSHR Occupancy)
    - Heading spanning those 3 columns is the directory name.
    """
    ws.views.sheetView[0].showGridLines = True
    sorted_folders = sorted(folder_records.keys(), key=natural_sort_key)

    # Collect all unique benchmarks across all folders
    all_benchmarks = set()
    benchmark_data = defaultdict(dict)

    for folder in sorted_folders:
        for rec in folder_records[folder]:
            bmark = rec["benchmark"]
            all_benchmarks.add(bmark)
            c_stats = rec["caches"]
            benchmark_data[bmark][folder] = {
                c: c_stats.get(c, {}).get("littles_law_L_total", 0.0)
                for c in CACHES
            }

    sorted_bmarks = sorted(all_benchmarks, key=natural_sort_key)

    # Row 1 & 2: Benchmark Header
    ws.merge_cells(start_row=1, start_column=1, end_row=2, end_column=1)
    bmark_header = ws.cell(row=1, column=1, value="Benchmark / Trace")
    style_cell(bmark_header, fill_color="1F497D", font_size=11, bold=True, font_color="FFFFFF")
    bmark_sub = ws.cell(row=2, column=1)
    bmark_sub.border = thin_border

    # Build directory columns
    col_idx = 2
    DIR_PALETTE = ["1F497D", "2F5597", "333F48", "41719C", "1B365D"]

    for i, folder in enumerate(sorted_folders):
        start_c = col_idx
        end_c = col_idx + 2
        dir_color = DIR_PALETTE[i % len(DIR_PALETTE)]

        # Row 1: Merged directory heading
        ws.merge_cells(start_row=1, start_column=start_c, end_row=1, end_column=end_c)
        dir_cell = ws.cell(row=1, column=start_c, value=folder)
        style_cell(dir_cell, fill_color=dir_color, font_size=11, bold=True, font_color="FFFFFF")

        for c in range(start_c, end_c + 1):
            cell = ws.cell(row=1, column=c)
            cell.border = thin_border
            if c != start_c:
                cell.fill = PatternFill(start_color=dir_color, end_color=dir_color, fill_type="solid")

        # Row 2: Sub-headings (L1D, L2C, LLC Little's Law Concurrency L = lambda * W)
        sub_names = ["L1D", "L2C", "LLC"]
        sub_colors = [CACHE_COLORS["L1D"], CACHE_COLORS["L2C"], CACHE_COLORS["LLC"]]
        for offset, (name, color) in enumerate(zip(sub_names, sub_colors)):
            c_cell = ws.cell(row=2, column=start_c + offset, value=f"{name} Little's Law L")
            style_cell(c_cell, fill_color=color, font_size=10, bold=True, font_color="FFFFFF")
            c_cell.border = thin_border

        col_idx += 3

    # Populate Data Rows
    for bmark in sorted_bmarks:
        row = [bmark]
        for folder in sorted_folders:
            folder_stats = benchmark_data[bmark].get(folder, {})
            for c in CACHES:
                row.append(folder_stats.get(c, 0.0))
        ws.append(row)

    # Average Row at the bottom
    start_row = 3
    end_row = 2 + len(sorted_bmarks)
    avg_row = ["Average"]
    col_idx = 2
    for folder in sorted_folders:
        for _ in CACHES:
            col_letter = get_column_letter(col_idx)
            avg_row.append(f"=AVERAGE({col_letter}{start_row}:{col_letter}{end_row})")
            col_idx += 1
    ws.append(avg_row)

    # Style Average row
    avg_row_idx = ws.max_row
    for c_idx in range(1, len(avg_row) + 1):
        cell = ws.cell(row=avg_row_idx, column=c_idx)
        cell.font = Font(name="Calibri", size=10, bold=True)
        cell.fill = PatternFill(start_color="D9E1F2", end_color="D9E1F2", fill_type="solid")
        cell.border = thin_border
        if c_idx > 1:
            cell.number_format = "0.0000"

    ws.freeze_panes = "B3"
    auto_fit_columns(ws)

    # Number formatting for data cells
    for row in ws.iter_rows(min_row=3, max_row=end_row):
        for cell in row:
            cell.border = thin_border
            if isinstance(cell.value, float) or (isinstance(cell.value, int) and cell.column != 1):
                cell.number_format = "0.0000"


def format_excel_by_folder(output_filepath, folder_records):
    """Creates workbook where Summary is the first sheet, followed by each folder sheet."""
    wb = Workbook()
    used_names = {"Summary"}
    thin_border = Border(
        left=Side(style="thin", color="D9D9D9"),
        right=Side(style="thin", color="D9D9D9"),
        top=Side(style="thin", color="D9D9D9"),
        bottom=Side(style="thin", color="D9D9D9"),
    )

    # 1. Summary sheet at the start
    ws_summary = wb.active
    ws_summary.title = "Summary"
    write_summary_sheet(ws_summary, folder_records, thin_border)

    # 2. Individual sheets for each folder
    for folder_name in sorted(folder_records.keys(), key=natural_sort_key):
        sheet_title = make_unique_sheet_name(folder_name, used_names)
        ws_folder = wb.create_sheet(title=sheet_title)

        records = folder_records[folder_name]
        records.sort(key=lambda x: natural_sort_key(x["benchmark"]))
        write_cache_sheet(ws_folder, records, thin_border)

    os.makedirs(output_filepath.parent, exist_ok=True)
    wb.save(output_filepath)
    print(f"Successfully generated Excel workbook with Summary + {len(folder_records)} folder sheets at:")
    print(f"  -> {output_filepath}")


def main():
    parser = argparse.ArgumentParser(
        description="Extract and calculate MSHR Occupancy of L1, L2, LLC using Little's Law (L = lambda * W). "
                    "Each folder gets a separate sheet containing L1D, L2C, and LLC data together."
    )
    parser.add_argument(
        "-d",
        "--results-dir",
        type=Path,
        default=DEFAULT_RESULTS_DIR,
        help=f"Directory containing simulation output logs (default: {DEFAULT_RESULTS_DIR})",
    )
    parser.add_argument(
        "-o",
        "--output-file",
        type=Path,
        default=DEFAULT_OUTPUT_FILE,
        help=f"Output Excel file path (.xlsx) (default: {DEFAULT_OUTPUT_FILE})",
    )
    parser.add_argument(
        "-f",
        "--filter",
        type=str,
        default=None,
        help="Optional substring filter for filenames or subdirectories.",
    )

    args = parser.parse_args()

    results_dir = args.results_dir.resolve()
    output_file = args.output_file.resolve()

    if not results_dir.exists():
        raise SystemExit(f"Error: Results directory does not exist: {results_dir}")

    print(f"Scanning for ChampSim log files in: {results_dir}")
    log_files = []
    for root, _, files in os.walk(results_dir):
        for file in files:
            p = Path(root) / file
            if args.filter and args.filter not in str(p):
                continue
            if file.startswith(".") or file.endswith((".py", ".xlsx", ".csv", ".sh", ".gz", ".tar")):
                continue
            log_files.append(p)

    log_files.sort(key=natural_sort_key)
    print(f"Found {len(log_files)} candidate files. Parsing...")

    folder_records = defaultdict(list)
    parsed_count = 0

    for filepath in log_files:
        res = parse_simulation_file(filepath)
        if not res:
            continue

        rel_dir = str(filepath.parent.relative_to(results_dir))
        folder_key = rel_dir if rel_dir != "." else "root"

        for cpu_id, data in res.items():
            if not data["caches"]:
                continue
            folder_records[folder_key].append({
                "benchmark": filepath.name,
                "folder": folder_key,
                "cpu": cpu_id,
                "instructions": data["instructions"],
                "cycles": data["cycles"],
                "ipc": data["ipc"],
                "caches": data["caches"],
            })
            parsed_count += 1

    if not folder_records:
        print("No valid simulation log records found with MSHR data.")
        return

    print(f"Successfully parsed {parsed_count} simulation runs across {len(folder_records)} folders.")
    format_excel_by_folder(output_file, folder_records)


if __name__ == "__main__":
    main()
