"""Compares two USF_STATEHASH runs (netplay.c): the first frame whose hashes differ, then for the frames after it the
pages of .data (0xA83000 + 4 KiB * n) that differ, and how often each does.
usage: statediff.py a.hash b.hash [frames to show]
"""
import sys
from collections import Counter

DATA_LO, NPAGES = 0xA83000, (0xB02000 - 0xA83000) // 4096


def load(path):
    frames = [int(l.split()[0]) for l in open(path)]
    raw = open(path + ".pages", "rb").read()
    pages = [raw[i * NPAGES * 8:(i + 1) * NPAGES * 8] for i in range(len(raw) // (NPAGES * 8))]
    return frames[:len(pages)], pages


fa, pa = load(sys.argv[1])
fb, pb = load(sys.argv[2])
n = min(len(pa), len(pb))
print(f"frames: {len(pa)} and {len(pb)}")
first, counts, seen = None, Counter(), 0
for i in range(n):
    if pa[i] == pb[i]:
        continue
    diff = [k for k in range(NPAGES) if pa[i][k * 8:k * 8 + 8] != pb[i][k * 8:k * 8 + 8]]
    if first is None:
        first = fa[i]
    counts.update(diff)
    seen += 1
    if seen <= int(sys.argv[3] if len(sys.argv) > 3 else 5):
        print(f"frame {fa[i]}: pages " + " ".join(f"{DATA_LO + k * 4096:06x}" for k in diff))
if first is None:
    print(f"identical on all {n} frames")
else:
    print(f"first difference at frame {first}; {seen} of {n} frames differ")
    for k, c in counts.most_common(20):
        print(f"  page {DATA_LO + k * 4096:06x}: {c} frames")
