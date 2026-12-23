#!/usr/bin/env python3
"""Plot measured rounds, without combining the two workload protocols."""
import argparse
import csv
from pathlib import Path
from statistics import mean

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import LinearSegmentedColormap
from matplotlib.ticker import PercentFormatter

from chal_data import NAMES
from challenge1 import DEFAULT_OUTPUT

LABELS = ["RR", "Stride", "SJF", "SRTF", "HRRN", "EDF", "MLFQ", "MLQ",
          "FIFO", "Priority NP", "Priority P", "Priority RR", "Lottery"]
INK, MUTED = "#132d43", "#435e70"
plt.rcParams.update({"text.color": INK, "axes.labelcolor": INK, "xtick.color": INK,
                     "ytick.color": INK, "font.size": 11, "savefig.dpi": 180})


def read(path):
    with path.open() as f:
        return list(csv.DictReader(f))


def compare(root, folder):
    rows = {(r["algo"], r["workload"]): r for r in read(root / "controlled/summary.csv")}
    fig, axes = plt.subplots(1, 3, figsize=(12.4, 7.5), sharey=True)
    fig.subplots_adjust(left=.115, bottom=.12, right=.98, top=.8, wspace=.09)
    fig.text(.026, .937, "Controlled releases   /   W1–W4", fontsize=19, weight="bold")
    fig.text(.026, .887, "Median of five rounds, in ms. Darker cells indicate larger values within each panel.",
             color=MUTED)
    workloads = ["W1", "W2", "W3", "W4"]
    metrics = [("response_ms", "Mean response", "#175388"),
               ("turnaround_ms", "Mean turnaround", "#02695e"),
               ("wait_sd_ms", "Wait time SD", "#753e78")]
    for ax, (key, title, color) in zip(axes, metrics):
        values = np.array([[float(rows[a, w][key + "_median"]) for w in workloads] for a in NAMES])
        cmap = LinearSegmentedColormap.from_list(key, ["#f6f9fb", color])
        ax.imshow(values, aspect="auto", cmap=cmap, vmin=0, vmax=values.max())
        ax.set_xticks(range(4), workloads)
        ax.xaxis.tick_top()
        ax.set_yticks(range(len(NAMES)), LABELS)
        ax.set_title(title, loc="left", weight="bold", pad=27, color=color)
        ax.tick_params(length=0, pad=5)
        ax.set_xticks(np.arange(.5, 4, 1), minor=True)
        ax.set_yticks(np.arange(.5, len(NAMES), 1), minor=True)
        ax.tick_params(which="minor", length=0)
        ax.grid(which="minor", color="white", linewidth=1.5)
        ax.spines[:].set_visible(False)
        for (i, j), value in np.ndenumerate(values):
            ax.text(j, i, f"{value:.1f}", ha="center", va="center", fontsize=10,
                    color="white" if value > .57 * values.max() else INK)
    fig.text(.026, .05, "W1   Mixed lengths          W2   100 ms spacing          W3   Seven short jobs + one long job          W4   Mixed priorities",
             color=MUTED, fontsize=10.5)
    fig.savefig(folder / "controlled.png")
    plt.close(fig)


def shares(root, folder):
    rows = read(root / "special/shares.csv")
    fig, ax = plt.subplots(figsize=(10, 5.7))
    fig.subplots_adjust(left=.09, bottom=.15, right=.975, top=.77)
    fig.text(.04, .91, "CPU share under continuous competition", fontsize=18, weight="bold")
    fig.text(.04, .846, "P4    /    3,000 ms per round. Points show mean work share, bars span five rounds.", color=MUTED)
    x = np.arange(1, 6)
    ax.set_axisbelow(True)
    ax.grid(axis="y", color="#dce5ec")
    ax.plot(x, x / 15, "--", lw=1.5, color="#8998a3", label="Weight / 15")
    for offset, algo, color, symbol in [(-.16, "rr", "#175388", "o"), (0, "stride", "#008577", "s"),
                                        (.16, "lottery", "#c75017", "D")]:
        data = [[float(r["work_share"]) for r in rows if r["algo"] == algo and int(r["priority"]) == i]
                for i in x]
        avg = np.array([mean(v) for v in data])
        ax.errorbar(x + offset, avg, yerr=[avg - np.min(data, axis=1), np.max(data, axis=1) - avg],
                    fmt=symbol, color=color, capsize=5, elinewidth=1.7, markersize=7,
                    label=LABELS[NAMES.index(algo)])
    ax.legend(loc="upper left", frameon=False, ncol=2)
    ax.set_xlabel("Job weight", labelpad=8)
    ax.set_xticks(x)
    ax.set_xlim(.55, 5.45)
    ax.set_ylim(bottom=0, top=max(.45, ax.get_ylim()[1]))
    ax.yaxis.set_major_formatter(PercentFormatter(1, decimals=0))
    ax.spines[:].set_visible(False)
    ax.tick_params(length=0, pad=7)
    fig.savefig(folder / "shares.png")
    plt.close(fig)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUTPUT)
    root = parser.parse_args().out
    folder = root / "figures"
    folder.mkdir(exist_ok=True)
    compare(root, folder)
    shares(root, folder)
