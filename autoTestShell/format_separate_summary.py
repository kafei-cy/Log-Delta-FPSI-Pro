#!/usr/bin/env python3

import argparse
import csv
from collections import defaultdict
from pathlib import Path


PROTOCOL_ORDER = {
    "L0": [
        "li_sep_opprf_ecs_sspeqt_ps",
        "li_sep_opprf_ecs_ps_peqt",
        "li_sep_opprf_and",
        "li_sep_soprf_ecss",
        "li_sep_soprf_and",
    ],
    "L1": [
        "lp_sep_opprf_ecips_ps_ifmat",
        "lp_sep_opprf_ecips_ssifmat_ps",
        "lp_sep_soprf_ecips",
    ],
    "L2": [
        "lp_sep_opprf_ecips_ps_ifmat",
        "lp_sep_opprf_ecips_ssifmat_ps",
        "lp_sep_soprf_ecips",
    ],
}

METRIC_ORDER = ["L0", "L1", "L2"]


def sort_int(values):
    return sorted(values, key=lambda value: int(value))


def metric_label(row):
    if row["metric"] == "L_infty":
        return "L0"
    if row["metric"] == "L_p":
        if row["p"] == "1":
            return "L1"
        if row["p"] == "2":
            return "L2"
    return row["metric"]


def load_rows(path):
    with path.open(newline="") as handle:
        reader = csv.DictReader(handle, delimiter="\t")
        return [row for row in reader if row.get("status") == "SUCCESS"]


def build_indexes(rows):
    time_index = {}
    comm_index = {}
    metrics = set()
    protocols = defaultdict(set)
    mms = defaultdict(lambda: defaultdict(set))
    ds = defaultdict(lambda: defaultdict(lambda: defaultdict(set)))
    deltas = set()

    for row in rows:
        metric = metric_label(row)
        protocol = row["protocol"]
        mm = row["mm"]
        d = row["d"]
        delta = row["delta"]

        metrics.add(metric)
        protocols[metric].add(protocol)
        mms[metric][protocol].add(mm)
        ds[metric][protocol][mm].add(d)
        deltas.add(delta)

        key = (metric, protocol, mm, d, delta)
        time_index[key] = f"{float(row['time_ms']) / 1000.0:.3f}"
        comm_index[key] = row["comm_MB"]

    return time_index, comm_index, metrics, protocols, mms, ds, sort_int(deltas)


def protocol_order(metric, protocols):
    ordered = [name for name in PROTOCOL_ORDER.get(metric, []) if name in protocols]
    ordered += sorted(protocols - set(ordered))
    return ordered


def write_excel_tsv(path, rows):
    time_index, comm_index, metrics, protocols, mms, ds, delta_list = build_indexes(rows)
    metric_order = [m for m in METRIC_ORDER if m in metrics]
    metric_order += sorted(metrics - set(metric_order))

    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="", encoding="utf-8") as handle:
        writer = csv.writer(handle, delimiter="\t")
        header = ["metric", "protocol", "mm", "n", "d"]
        for delta in delta_list:
            header.extend([f"{delta}_comm_MB", f"{delta}_time_s"])
        writer.writerow(header)

        for metric in metric_order:
            for protocol in protocol_order(metric, protocols[metric]):
                for mm in sort_int(mms[metric][protocol]):
                    n_value = 1 << int(mm)
                    for d in sort_int(ds[metric][protocol][mm]):
                        line = [metric, protocol, mm, n_value, d]
                        for delta in delta_list:
                            key = (metric, protocol, mm, d, delta)
                            line.extend([comm_index.get(key, ""), time_index.get(key, "")])
                        writer.writerow(line)


def main():
    parser = argparse.ArgumentParser(
        description="Format separate suite TSV into Excel-friendly TSV."
    )
    parser.add_argument("summary", type=Path, help="Input separate summary TSV")
    parser.add_argument("output", type=Path, help="Output TSV path")
    args = parser.parse_args()

    rows = load_rows(args.summary)
    if not rows:
        raise SystemExit(f"no SUCCESS rows found in {args.summary}")

    write_excel_tsv(args.output, rows)


if __name__ == "__main__":
    main()
