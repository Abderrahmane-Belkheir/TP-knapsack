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


def fully_solved_sizes(rows, names):
    solved = defaultdict(set)
    instances = defaultdict(set)
    for row in rows:
        instances[row["n"]].add(row["instance"])
        if row["status"] == "ok":
            solved[row["instance"]].add(row["algorithm"])
    sizes = {n for n, found in instances.items()
             if all(set(names) <= solved[name] for name in found)}
    return [row for row in rows if row["n"] in sizes]


def series(rows, name, column):
    groups = defaultdict(list)
    for row in rows:
        if row["algorithm"] == name:
            groups[row["n"]].append(row)

    points = []
    for n in sorted(groups):
        values = [float(row[column]) for row in groups[n] if row["status"] == "ok"]
        if values and len(values) == len(groups[n]):
            points.append((n, sum(values) / len(values)))
    return points


def draw(data, path, title, ylabel, log_y=True):
    figure, axes = plt.subplots(figsize=(8, 5))

    for name, points in data.items():
        if log_y:
            points = [point for point in points if point[1] > 0]
        if not points:
            continue
        label, color, line, marker = STYLES[name]
        axes.plot([p[0] for p in points], [p[1] for p in points], color=color,
                  linestyle=line, linewidth=2, marker=marker, markersize=7, label=label)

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
    figure.text(0.01, 0.01, "A point is shown only where every instance of that size was solved",
                fontsize=8, color="#555555")
    figure.tight_layout(rect=(0, 0.03, 1, 1))
    figure.savefig(path, dpi=200)
    plt.close(figure)


FAILED = {"timeout", "out_of_memory", "too_large", "crash", "error"}
FAMILY_ALGORITHMS = EXHAUSTIVE + ["dp_bottom_up"]


def draw_families(rows, path):
    families = sorted({row["family"] for row in rows})
    columns = 5
    lines = -(-len(families) // columns)
    figure, grid = plt.subplots(lines, columns, figsize=(18, 4 * lines), sharex=True,
                                sharey=True, squeeze=False)

    for axes, family in zip(grid.flat, families):
        subset = [row for row in rows if row["family"] == family]
        for rank, name in enumerate(FAMILY_ALGORITHMS):
            label, color, line, marker = STYLES[name]
            points = [p for p in series(subset, name, "time_ms") if p[1] > 0]
            axes.plot([p[0] for p in points], [p[1] for p in points], color=color,
                      linestyle=line, linewidth=2, marker=marker, markersize=6)
            failed = sorted({row["n"] for row in subset
                             if row["algorithm"] == name and row["status"] in FAILED})
            axes.plot(failed, [0.95 - 0.07 * rank] * len(failed), linestyle="none", marker="x", markersize=9,
                      markeredgewidth=2, color=color, transform=axes.get_xaxis_transform())
        axes.set_xscale("log")
        axes.set_yscale("log")
        axes.set_title(family.replace("_", " "), fontsize=10)
        axes.grid(True, color="#e5e5e5", linewidth=0.8)
        axes.spines[["top", "right"]].set_visible(False)

    for axes in grid.flat[len(families):]:
        axes.set_visible(False)
    for axes in grid[-1]:
        axes.set_xlabel("Number of items n (log scale)")
    for axes in grid[:, 0]:
        axes.set_ylabel("Time (ms, log scale)")

    handles = [plt.Line2D([], [], color=STYLES[name][1], linestyle=STYLES[name][2],
                          marker=STYLES[name][3], linewidth=2) for name in FAMILY_ALGORITHMS]
    handles.append(plt.Line2D([], [], color="#333333", linestyle="none", marker="x",
                              markeredgewidth=2))
    names = [STYLES[name][0] for name in FAMILY_ALGORITHMS] + ["x: failed (timeout or limit)"]
    figure.suptitle("Exhaustive search and DP, average per family", y=0.99, fontsize=14)
    figure.legend(handles, names, loc="upper center", bbox_to_anchor=(0.5, 0.95), ncol=5,
                  frameon=False)
    figure.tight_layout(rect=(0, 0, 1, 0.89))
    figure.savefig(path, dpi=200)
    plt.close(figure)


def count_disagreements(rows):
    exact = set(EXHAUSTIVE + DYNAMIC)
    values = defaultdict(set)
    for row in rows:
        if row["algorithm"] in exact and row["status"] == "ok":
            values[row["instance"]].add(float(row["value"]))
    compared = sum(1 for found in values.values() if len(found) >= 1)
    different = [name for name, found in values.items() if len(found) > 1]
    print(f"instances with exact results: {compared}, disagreeing: {len(different)}")
    for name in different[:10]:
        print("  disagreement:", name)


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
    count_disagreements(rows)

    def times(names, subset):
        return {name: series(subset, name, "time_ms") for name in names}

    draw(times(EXHAUSTIVE, rows), output / "1_exhaustive_time.png",
         "Exhaustive search: execution time", "Average time (ms, log scale)")
    draw(times(DYNAMIC, rows), output / "2_dp_time.png",
         "Dynamic programming: execution time", "Average time (ms, log scale)")
    both = EXHAUSTIVE + DYNAMIC
    draw(times(both, fully_solved_sizes(rows, both)), output / "3_exhaustive_vs_dp.png",
         "Exhaustive search vs DP (sizes fully solved by all)", "Average time (ms, log scale)")
    draw_families(rows, output / "1b_exhaustive_by_family.png")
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
