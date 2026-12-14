import csv
import sys
from collections import Counter, defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

STYLES = {
    "dfs_recursive": ("DFS recursive", "#2a78d6", "-", "o"),
    "dfs_iterative": ("DFS iterative", "#eb6834", "-", "s"),
    "bfs": ("BFS", "#1baf7a", "-", "^"),
    "dp_top_down": ("DP top-down", "#4a3aa7", "-", "D"),
    "dp_bottom_up": ("DP bottom-up", "#4a3aa7", "--", "v"),
    "greedy_value": ("Greedy: highest value", "#2a78d6", "-", "o"),
    "greedy_weight": ("Greedy: lowest weight", "#eb6834", "-", "s"),
    "greedy_ratio": ("Greedy: best ratio", "#1baf7a", "-", "^"),
}
EXHAUSTIVE = ["dfs_recursive", "dfs_iterative", "bfs"]
DYNAMIC = ["dp_top_down", "dp_bottom_up"]
GREEDY = ["greedy_value", "greedy_weight", "greedy_ratio"]


def read_results(path):
    with open(path, newline="") as file:
        rows = list(csv.DictReader(file))
    for row in rows:
        row["n"] = int(row["n"])
    return rows


def solved_by_all(rows, names):
    solved = defaultdict(set)
    for row in rows:
        if row["status"] == "ok":
            solved[row["instance"]].add(row["algorithm"])
    return [row for row in rows if set(names) <= solved[row["instance"]]]


def series(rows, name, column):
    groups = defaultdict(list)
    for row in rows:
        if row["algorithm"] == name:
            groups[row["n"]].append(row)

    points = []
    for n in sorted(groups):
        values = [float(row[column]) for row in groups[n] if row["status"] == "ok"]
        if values:
            points.append((n, sum(values) / len(values), len(values) == len(groups[n])))
    return points


def draw(data, path, title, ylabel, log_y=True):
    figure, axes = plt.subplots(figsize=(8, 5))
    partial_shown = False

    for name, points in data.items():
        if log_y:
            points = [point for point in points if point[1] > 0]
        if not points:
            continue
        label, color, line, marker = STYLES[name]
        axes.plot([p[0] for p in points], [p[1] for p in points], color=color,
                  linestyle=line, linewidth=2, marker=marker, markersize=7, label=label)
        partial = [p for p in points if not p[2]]
        if partial:
            partial_shown = True
            axes.plot([p[0] for p in partial], [p[1] for p in partial], linestyle="none",
                      marker=marker, markersize=7, markerfacecolor="white",
                      markeredgecolor=color, markeredgewidth=1.5)

    if not axes.lines:
        plt.close(figure)
        print("no data for", path.name)
        return

    axes.set_xscale("log")
    sizes = sorted({point[0] for points in data.values() for point in points})
    axes.set_xticks(sizes, [str(n) for n in sizes], rotation=45)
    axes.set_xticks([], minor=True)
    if log_y:
        axes.set_yscale("log")
    axes.set_title(title)
    axes.set_xlabel("Number of items n (log scale)")
    axes.set_ylabel(ylabel)
    axes.grid(True, color="#e5e5e5", linewidth=0.8)
    axes.spines[["top", "right"]].set_visible(False)
    axes.legend(frameon=False)
    if partial_shown:
        figure.text(0.01, 0.01, "Hollow marker: average of the solved instances only",
                    fontsize=8, color="#555555")
    figure.tight_layout(rect=(0, 0.03, 1, 1))
    figure.savefig(path, dpi=200)
    plt.close(figure)


def quality_gap(rows):
    best = {row["instance"]: float(row["value"]) for row in rows
            if row["algorithm"] == "greedy_ratio" and row["status"] == "ok"}
    gaps = []
    for row in rows:
        if row["algorithm"] in GREEDY and row["status"] == "ok" and best.get(row["instance"]):
            optimum = best[row["instance"]]
            gap = (optimum - float(row["value"])) / optimum * 100
            gaps.append({**row, "gap": gap})
    return gaps


def cell(rows):
    if not rows:
        return "-"
    times = [float(row["time_ms"]) for row in rows if row["status"] == "ok"]
    if len(times) == len(rows):
        return f"{sum(times) / len(times):.4g}"
    failures = Counter(row["status"] for row in rows if row["status"] != "ok")
    text = ", ".join(f"{count} {status}" for status, count in failures.items())
    if times:
        return f"{sum(times) / len(times):.4g} ({text})"
    return text


def write_table(rows, names, path):
    sizes = sorted({row["n"] for row in rows})
    header = ["n"] + [STYLES[name][0] + " (ms)" for name in names]
    lines = ["| " + " | ".join(header) + " |", "|" + "---|" * len(header)]
    for n in sizes:
        cells = [cell([r for r in rows if r["n"] == n and r["algorithm"] == name])
                 for name in names]
        lines.append("| " + " | ".join([str(n)] + cells) + " |")
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")


def main():
    source = sys.argv[1] if len(sys.argv) > 1 else "results.csv"
    output = Path(sys.argv[2] if len(sys.argv) > 2 else "figures")
    output.mkdir(parents=True, exist_ok=True)
    rows = read_results(source)

    def times(names, subset):
        return {name: series(subset, name, "time_ms") for name in names}

    draw(times(EXHAUSTIVE, rows), output / "1_exhaustive_time.png",
         "Exhaustive search: execution time", "Average time (ms, log scale)")
    draw(times(DYNAMIC, rows), output / "2_dp_time.png",
         "Dynamic programming: execution time", "Average time (ms, log scale)")
    both = EXHAUSTIVE + DYNAMIC
    draw(times(both, solved_by_all(rows, both)), output / "3_exhaustive_vs_dp.png",
         "Exhaustive search vs DP (instances solved by all)", "Average time (ms, log scale)")
    draw(times(GREEDY, rows), output / "4_greedy_time.png",
         "Greedy strategies: execution time", "Average time (ms, log scale)")

    gaps = quality_gap(rows)
    draw({name: series(gaps, name, "gap") for name in GREEDY}, output / "5_greedy_quality.png",
         "Greedy strategies: loss compared with best ratio", "Average value lost (%)",
         log_y=False)
    draw({name: series(rows, name, "memory_mb") for name in both}, output / "6_memory.png",
         "Peak memory of the 0/1 algorithms", "Average peak memory (MB, log scale)")

    write_table(rows, EXHAUSTIVE, output / "table_exhaustive.md")
    write_table(rows, DYNAMIC, output / "table_dp.md")
    write_table(rows, GREEDY, output / "table_greedy.md")
    print("saved in", output)


if __name__ == "__main__":
    main()
