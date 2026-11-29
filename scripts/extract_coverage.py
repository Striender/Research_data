#!/usr/bin/env python3
"""Extract load misses and calculate coverage for L1D, L2C, and LLC.

Coverage formula:
    (baseline_load_miss - extracted_load_miss) * 100 / baseline_load_miss

The baseline miss counts are matched to result files by natural trace order.
Each directory containing ChampSim result files is written to one Excel sheet.
"""

import argparse
import os
import re
from decimal import Decimal, getcontext

try:
    from openpyxl import Workbook
    from openpyxl.styles import Alignment, Font
except ImportError:
    raise SystemExit(
        "The 'openpyxl' library is required. Install it with: pip install openpyxl"
    )


SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.normpath(os.path.join(SCRIPT_DIR, ".."))

DEFAULT_RESULTS_DIR = os.path.join(PROJECT_ROOT, "results_bingo/cache_seni_test1/48KB/pref_l1/bingo_dpc3" )
DEFAULT_OUTPUT_FILE = os.path.join(
    PROJECT_ROOT, "Excel_Output/BPS1/48KB_L1D_Cache_Bingo_coverage.xlsx"
)

CACHE_LEVELS = ("L1D", "L2C", "LLC")
EXPECTED_TRACE_COUNT = 26

BASELINE_LOAD_MISSES = {
    "L1D": [
      1988997,
11958660,
2417841,
13718536,
10138009,
10507634,
1956354,
10874543,
10664093,
10266683,
1870245,
1537283,
2128693,
3758268,
2275514,
7111139,
7915920,
8782103,
8160806,
8486779,
7111605,
8782721,
8637616,
8771634,
7111270,
8161769,
7111248,
8170126,
8782770,
7253517,
6765000,
6674430,
6670105,
6941582,
6934682,
6942184,
7000290,
7000904,
7000720,
48038470,
25561493,
185230,
17810562,
67252878,
185290,
27344475,
46744931,
25554214,
185302,
33931814,
27836065,
25561507,
66484083,
17758804,
9638345,
1560313,
5648306,
1674719,
1641947,
1750880,
4110369,
4191866,
4146175,
10969705,
13695122,
17364717,
10380285,
4498669


    ],
    "L2C": [
       1178751,
1365331,
511222,
1427811,
4942167,
1390005,
1065203,
6000420,
5720655,
5206840,
729093,
428130,
903210,
627195,
786138,
7110653,
7114365,
7119504,
7116743,
7124434,
7110906,
7119787,
7118508,
7111433,
7110407,
7116740,
7110228,
7116772,
7119771,
7111126,
6735759,
6601912,
6596318,
6933772,
6924427,
6930911,
6996007,
6996707,
6996432,
3195634,
1572485,
24548,
1406296,
1682836,
7297,
1706119,
3611687,
1565353,
7565,
2081310,
1820701,
1562646,
1106355,
1041734,
891081,
581175,
840226,
734912,
404300,
717880,
1319100,
1318416,
1319713,
3170294,
3459985,
223962,
3048858,
1183759

    ],
    "LLC": [
       425804,
450203,
489622,
754009,
4686590,
674500,
616721,
5914648,
5549019,
4937241,
593629,
108046,
733487,
568425,
233363,
7110269,
7113731,
7118835,
7116481,
7124189,
7110498,
7119136,
7117890,
7110530,
7110078,
7116392,
7109813,
7116105,
7119121,
7110690,
6398392,
6265505,
6258212,
6839403,
6828485,
6815736,
6992027,
6992493,
6980725,
2574870,
1481908,
10979,
1277266,
1675333,
1152,
436347,
2461472,
1473057,
1016,
1282937,
1631760,
1475267,
1092875,
946424,
459417,
136143,
633928,
417007,
127993,
504343,
1028803,
1019288,
1027126,
3122579,
3459930,
223720,
2997401,
80704

    ],
}

LOAD_MISS_RE = re.compile(
    r"^(L1D|L2C|LLC) LOAD\s+ACCESS:\s+\d+\s+HIT:\s+\d+\s+MISS:\s+(\d+)",
    flags=re.MULTILINE,
)


def natural_sort_key(value):
    return [
        int(part) if part.isdigit() else part.lower()
        for part in re.split(r"(\d+)", value)
    ]


def parse_load_misses(filepath):
    with open(filepath, "r", errors="ignore") as result_file:
        content = result_file.read()

    metrics = {}
    for cache_name, load_misses in LOAD_MISS_RE.findall(content):
        metrics[cache_name] = int(load_misses)

    return metrics


def coverage_percent(baseline_misses, extracted_misses):
    if baseline_misses == 0 or extracted_misses is None:
        return None

    getcontext().prec = 50
    coverage = (
        (Decimal(baseline_misses) - Decimal(extracted_misses))
        * Decimal(100)
        / Decimal(baseline_misses)
    )
    return float(coverage.quantize(Decimal("0.01")))


def collect_folder_records(results_dir):
    folder_records = {}

    for root, directories, files in os.walk(results_dir):
        directories.sort(key=natural_sort_key)
        result_files = [
            filename
            for filename in sorted(files, key=natural_sort_key)
            if os.path.isfile(os.path.join(root, filename))
        ]

        records = []
        for trace_index, filename in enumerate(result_files):
            filepath = os.path.join(root, filename)
            metrics = parse_load_misses(filepath)
            if not metrics:
                continue

            records.append(
                {
                    "trace_index": trace_index,
                    "trace": filename,
                    "metrics": metrics,
                }
            )

        if not records:
            continue

        relative_folder = os.path.relpath(root, results_dir)
        folder_name = (
            os.path.basename(os.path.abspath(results_dir))
            if relative_folder == "."
            else relative_folder
        )
        folder_records[folder_name] = records

    return folder_records


def make_unique_sheet_name(folder_name, used_names):
    sheet_name = folder_name.replace(os.sep, "_")
    sheet_name = re.sub(r'[:\\/*?\[\]]', "_", sheet_name)[:31] or "Results"

    original_name = sheet_name
    counter = 1
    while sheet_name in used_names:
        suffix = f"_{counter}"
        sheet_name = original_name[: 31 - len(suffix)] + suffix
        counter += 1

    used_names.add(sheet_name)
    return sheet_name


def write_sheet(worksheet, records):
    headers = ["Trace"]
    for cache_name in CACHE_LEVELS:
        headers.extend(
            [
                f"{cache_name} Baseline Load Miss",
                f"{cache_name} Extracted Load Miss",
                f"{cache_name} Coverage %",
            ]
        )

    worksheet.append(headers)

    for cell in worksheet[1]:
        cell.font = Font(bold=True)
        cell.alignment = Alignment(horizontal="center")

    sorted_records = sorted(records, key=lambda item: natural_sort_key(item["trace"]))

    if len(sorted_records) != EXPECTED_TRACE_COUNT:
        worksheet.append(
            [
                f"WARNING: found {len(sorted_records)} traces; "
                f"baseline list has {EXPECTED_TRACE_COUNT} entries."
            ]
        )

    for trace_index, record in enumerate(sorted_records):
        row = [record["trace"]]
        metrics = record["metrics"]

        for cache_name in CACHE_LEVELS:
            baseline_list = BASELINE_LOAD_MISSES[cache_name]
            baseline_misses = (
                baseline_list[trace_index]
                if trace_index < len(baseline_list)
                else None
            )
            extracted_misses = metrics.get(cache_name)

            row.extend(
                [
                    baseline_misses if baseline_misses is not None else "N/A",
                    extracted_misses if extracted_misses is not None else "N/A",
                    coverage_percent(baseline_misses, extracted_misses)
                    if baseline_misses is not None
                    else "N/A",
                ]
            )

        worksheet.append(row)

    worksheet.freeze_panes = "B2"
    worksheet.auto_filter.ref = worksheet.dimensions

    for column_cells in worksheet.columns:
        max_len = max(
            len(str(cell.value)) if cell.value is not None else 0
            for cell in column_cells
        )
        column_letter = column_cells[0].column_letter
        worksheet.column_dimensions[column_letter].width = min(max_len + 2, 45)


def write_workbook(folder_records, output_file):
    workbook = Workbook()
    default_sheet = workbook.active
    workbook.remove(default_sheet)

    used_names = set()
    for folder_name in sorted(folder_records, key=natural_sort_key):
        sheet_name = make_unique_sheet_name(folder_name, used_names)
        worksheet = workbook.create_sheet(sheet_name)
        write_sheet(worksheet, folder_records[folder_name])

    output_dir = os.path.dirname(os.path.abspath(output_file))
    os.makedirs(output_dir, exist_ok=True)
    workbook.save(output_file)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--results-dir",
        default=DEFAULT_RESULTS_DIR,
        help=f"directory to scan recursively (default: {DEFAULT_RESULTS_DIR})",
    )
    parser.add_argument(
        "--output",
        default=DEFAULT_OUTPUT_FILE,
        help=f"output .xlsx file (default: {DEFAULT_OUTPUT_FILE})",
    )
    args = parser.parse_args()

    if not os.path.isdir(args.results_dir):
        raise SystemExit(f"Results directory not found: {args.results_dir}")

    folder_records = collect_folder_records(args.results_dir)
    if not folder_records:
        raise SystemExit(f"No ChampSim load-miss stats found under: {args.results_dir}")

    write_workbook(folder_records, args.output)
    print(f"Wrote coverage workbook: {args.output}")


if __name__ == "__main__":
    main()
