#!/usr/bin/env python3
"""Draws the figures of docs/pages/_products/dapple.md from the prototype's solver.

Needs numpy and matplotlib. Writes docs/pages/assets/dapple/*.png.
"""

import dataclasses
import importlib.util
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.colors import LinearSegmentedColormap

root = Path(__file__).resolve().parents[3]
spec = importlib.util.spec_from_file_location("prototype", root / "scripts" / "turing-wave-prototype.py")
proto = importlib.util.module_from_spec(spec)
sys.modules["prototype"] = proto
spec.loader.exec_module(proto)

out = root / "docs" / "pages" / "assets" / "dapple"
out.mkdir(parents=True, exist_ok=True)
GROW, FADE, INK, PAPER = "#b8803f", "#8d8778", "#2b2822", "#f6f2e8"
COAT = LinearSegmentedColormap.from_list("coat", ["#eed6a8", "#4a2816"])
plt.rcParams.update({"font.family": "DejaVu Sans", "font.size": 10, "figure.facecolor": PAPER,
                     "axes.facecolor": PAPER, "text.color": INK, "axes.labelcolor": INK,
                     "axes.edgecolor": FADE, "xtick.color": INK, "ytick.color": INK,
                     "axes.spines.top": False, "axes.spines.right": False})


def save(fig, name):
    fig.savefig(out / name, dpi=130)
    plt.close(fig)


# 1. Which harmonics grow.
h = np.arange(1, 17)
p = proto.Params(harmonic=5, drive=0.5, width=1, rate=1)
rates = proto.linear(p, p.harmonic).real[h]
fig, ax = plt.subplots(figsize=(7.2, 3), constrained_layout=True)
ax.bar(h, np.maximum(rates, -1.5), color=[GROW if r > 0 else FADE for r in rates], width=0.7)
ax.axhline(0, color=INK, lw=0.8)
ax.set(xlabel="harmonic (stripes round the ring)", ylabel="growth rate", xticks=h, ylim=(-1.5, 0.75))
ax.text(5.6, 0.52, "these grow", color="#8a5a22", va="center")
ax.text(10.5, -0.75, "these fade\n(bars cut off at the bottom)", color=INK, ha="center", va="center",
        bbox={"facecolor": PAPER, "edgecolor": "none", "pad": 3})
save(fig, "growth.png")

# 2. Stripes over time.
fig, axes = plt.subplots(3, 1, figsize=(7.2, 6.2), constrained_layout=True)
for ax, (name, title) in zip(axes, [("slow-merge", "Merge: two stripes join, then a new one opens in the gap"),
                                    ("talker", "Talker: Unrest keeps new stripes arriving"),
                                    ("shimmer", "Shimmer: Drift slides the harmonics past each other")]):
    u = proto.evolve(proto.PRESETS[name], 5)[::5]
    rings = np.array([np.roll(proto.ring_of(s, proto.RING), proto.RING // 2) for s in u]).T
    top = np.abs(rings).max()
    ax.imshow(rings, aspect="auto", cmap=COAT, vmin=-top, vmax=top, extent=(0, 5, 0, 1), interpolation="bilinear")
    ax.set_title(title, loc="left", fontsize=10)
    ax.set(yticks=[], ylabel="round the ring")
axes[-1].set_xlabel("seconds")
save(fig, "stripes.png")

# 3. Focus.
fig, axes = plt.subplots(2, 2, figsize=(7.2, 4), constrained_layout=True, width_ratios=(1.5, 1))
for row, (focus, title) in zip(axes, [(0, "Focus 0: five equal stripes"), (1.2, "Focus 1.2: gathered at one side")]):
    s = proto.evolve(dataclasses.replace(proto.Params(edge=1), focus=focus), 6)[-1]
    ring = np.roll(proto.ring_of(s, proto.RING), proto.RING // 2)
    row[0].plot(np.linspace(0, 1, proto.RING), ring, color=GROW, lw=2)
    row[0].axhline(0, color=FADE, lw=0.6)
    row[0].set_title(title, loc="left", fontsize=10)
    row[0].set(xticks=[0, 1], yticks=[])
    db = 20 * np.log10(np.abs(s[h]) / np.abs(s).max() + 1e-9)
    row[1].bar(h, np.maximum(db + 60, 0), color=GROW, width=0.7)
    row[1].set(ylim=(0, 62), yticks=[0, 60], yticklabels=["-60 dB", "0"], xticks=[1, 5, 10, 15])
    print(title, "fundamental", round(db[0], 1), "dB")
axes[1, 0].set_xlabel("one cycle")
axes[1, 1].set_xlabel("harmonic")
save(fig, "focus.png")
