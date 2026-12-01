"""Plot mean slippage per order size and strategy from results/slippage.csv."""

import csv
import math
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt

ROOT = Path(__file__).resolve().parent.parent
CSV_PATH = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "results" / "slippage.csv"
PNG_PATH = Path(sys.argv[2]) if len(sys.argv) > 2 else ROOT / "results" / "slippage.png"

STRATEGIES = [
    ("single", "Single market order", "#257de0"),
    ("twap", "TWAP, 20 slices", "#f47230"),
]
INK = "#191919"
MUTED = "#666666"
GRID = "#e4e4e4"


def load(path):
    slippage = defaultdict(list)
    parents = defaultdict(list)
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            multiple = float(row["size_multiple"])
            slippage[(multiple, row["strategy"])].append(float(row["slippage_ticks"]))
            parents[multiple].append(int(row["parent_qty"]))
    return slippage, parents


def mean_and_interval(values):
    n = len(values)
    mean = sum(values) / n
    variance = sum((v - mean) ** 2 for v in values) / (n - 1)
    return mean, 1.96 * math.sqrt(variance / n)


def main():
    slippage, parents = load(CSV_PATH)
    multiples = sorted({multiple for multiple, _ in slippage})
    runs = len(slippage[(multiples[0], "single")])

    fig, axes = plt.subplots(1, len(multiples), figsize=(10, 4.6), facecolor="white")
    for ax, multiple in zip(axes, multiples):
        shares = sum(parents[multiple]) / len(parents[multiple])
        top = 0
        for position, (key, label, color) in enumerate(STRATEGIES):
            mean, interval = mean_and_interval(slippage[(multiple, key)])
            ax.bar(position, mean, width=0.62, color=color, yerr=interval,
                   error_kw={"ecolor": INK, "elinewidth": 1.2, "capsize": 4}, zorder=3)
            ax.text(position, mean + interval + 0.02 * max(mean, 1), f"{mean:.1f}",
                    ha="center", va="bottom", fontsize=11, color=INK, zorder=4)
            top = max(top, mean + interval)

        ax.set_ylim(0, top * 1.18)
        ax.set_xticks([0, 1])
        ax.set_xticklabels(["Single", "TWAP"], fontsize=10, color=INK)
        ax.set_title(f"{multiple:g}x depth (about {shares:.0f} shares)", fontsize=11,
                     color=INK, loc="left")
        ax.tick_params(axis="y", labelsize=9, colors=MUTED, length=0)
        ax.tick_params(axis="x", length=0)
        ax.grid(axis="y", color=GRID, linewidth=0.8, zorder=0)
        for side in ("top", "right", "left"):
            ax.spines[side].set_visible(False)
        ax.spines["bottom"].set_color(MUTED)
        ax.set_ylabel("slippage, ticks" if ax is axes[0] else "", fontsize=10, color=MUTED)

    handles = [plt.Rectangle((0, 0), 1, 1, color=color) for _, _, color in STRATEGIES]
    fig.legend(handles, [label for _, label, _ in STRATEGIES], loc="upper right",
               ncol=2, frameon=False, fontsize=10, bbox_to_anchor=(0.99, 0.96))
    fig.suptitle("Slippage of a large market buy: one order versus a TWAP, in a simulated market",
                 x=0.01, y=0.985, ha="left", fontsize=13, color=INK)
    fig.text(0.01, 0.01,
             f"Mean of {runs} runs per bar, lower is better. Whiskers are the 95% confidence "
             "interval of the mean. Each seed gives both strategies the same starting book.",
             fontsize=8.5, color=MUTED)
    fig.tight_layout(rect=(0, 0.04, 1, 0.92))
    fig.savefig(PNG_PATH, dpi=160)
    print(f"wrote {PNG_PATH}")


if __name__ == "__main__":
    main()