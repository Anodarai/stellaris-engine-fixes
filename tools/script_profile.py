"""Summarises the game's script_profiling.log (console `script_profiler`, or headless.py --script-profiler).

The log is a forest: each root is a script object the game timed (an event's immediate effect, a pop
faction's attraction, a CGameRules call, a triggered modifier...), and under it the triggers and effects
it ran, by keyword, indented two spaces per level. Times are inclusive and summed over all threads.

python tools/script_profile.py <script_profiling.log> [--days N] [--top 40] [--root REGEX] [--depth 6]
"""

import argparse
import collections
import re
import sys



LOGIC = {"none", "or", "and", "(and)", "nor", "not", "nand", "hidden_trigger"}


class Node:
    __slots__ = ("name", "ms", "hits", "children", "parent", "depth", "under")

    def __init__(self, name, ms, hits, depth, parent):
        self.name, self.ms, self.hits, self.depth, self.parent = name, ms, hits, depth, parent
        self.children = []

    @property
    def self_ms(self):
        return max(0.0, self.ms - sum(c.ms for c in self.children))


def parse(path):
    roots, stack = [], []
    with open(path, encoding="utf-8", errors="replace") as stream:
        for raw in stream:
            # name (padded to 100), root %, parent %, other %, total "123.456ms", hits
            fields = raw[100:].split()
            if len(fields) != 5 or not fields[3].endswith("ms") or not fields[4].isdigit():
                continue
            text = raw[:100].rstrip()
            name = text.lstrip(" ")
            ms, hits = float(fields[3][:-2]), int(fields[4])
            if name:
                depth = (len(text) - len(name)) // 2
            else:
                # An unnamed node (an implicit AND) is all padding: place it under the deepest open
                # node whose time matches its parent share.
                name, share, depth = "(and)", float(fields[1].rstrip("%")), 0
                for candidate in reversed(stack):
                    if candidate.ms > 0 and abs(100 * ms / candidate.ms - share) < 0.02 + 1e-6 * 100 / candidate.ms:
                        depth = candidate.depth + 1
                        break
            while stack and stack[-1].depth >= depth:
                stack.pop()
            parent = stack[-1] if stack else None
            node = Node(name, ms, hits, depth, parent)
            (parent.children if parent else roots).append(node)
            stack.append(node)
    return roots


def overhead_ms(roots):
    """The profiler's cost per timed child scope, in ms: the self time of logic blocks (whose own work is
    a loop over their children) divided by their children's hits."""
    self_ms = hits = 0
    for r in roots:
        for n in walk(r):
            if n is not r and n.name in LOGIC and n.children:
                self_ms += n.self_ms
                hits += sum(c.hits for c in n.children)
    return self_ms / hits if hits else 0.0


def count_under(node):
    node.under = sum(c.hits + count_under(c) for c in node.children)
    return node.under


def est(node, k):
    """The node's time without the profiler's cost of timing what ran under it."""
    return max(0.0, node.ms - k * node.under)


def kind(name):
    if name.startswith("CGameRules::"):
        return "game_rules"
    if "::" in name:
        return name.split("::")[0]
    head = name.split(".")[0]
    return head


def walk(node):
    yield node
    for child in node.children:
        yield from walk(child)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--days", type=float, default=0, help="measured days, to print ms/day")
    parser.add_argument("--top", type=int, default=40)
    parser.add_argument("--root", help="print the trees of roots matching this regex")
    parser.add_argument("--depth", type=int, default=6, help="tree depth for --root")
    parser.add_argument("--min-ms", type=float, default=1.0, help="hide tree nodes below this for --root")
    args = parser.parse_args()
    roots = parse(args.log)
    sys.setrecursionlimit(10000)
    for r in roots:
        count_under(r)
    k = overhead_ms(roots)
    per_day = (lambda ms: f"{ms / args.days:8.2f}") if args.days else (lambda ms: "")
    total = sum(r.ms for r in roots)
    total_est = sum(est(r, k) for r in roots)
    print(f"{len(roots)} roots, {total:.0f} ms recorded" + (f" ({total / args.days:.1f} ms/day)" if args.days else "")
          + f"; profiler cost {1e6 * k:.0f} ns per timed scope, {sum(r.under for r in roots)} scopes; "
          + f"estimated without it {total_est:.0f} ms" + (f" ({total_est / args.days:.1f} ms/day)" if args.days else "")
          + ". All threads; 'est' columns subtract the profiler's cost.")

    if args.root:
        pat = re.compile(args.root)
        for r in sorted((r for r in roots if pat.search(r.name)), key=lambda r: -r.ms):
            for n in walk(r):
                if n.depth - r.depth <= args.depth and n.ms >= args.min_ms:
                    print(f"{'  ' * (n.depth - r.depth)}{n.name:<70.70s} {n.ms:10.1f} ms est {est(n, k):9.1f} {n.hits:9d}")
        return

    print("\n== By kind ==")
    kinds = collections.defaultdict(lambda: [0.0, 0.0, 0, 0])
    for r in roots:
        entry = kinds[kind(r.name)]
        entry[0] += r.ms
        entry[1] += est(r, k)
        entry[2] += r.hits
        entry[3] += 1
    print(f"{'kind':<40s} {'recorded':>10s}    {'est':>10s} {'est/day' if args.days else ''}")
    for name, (ms, e, hits, count) in sorted(kinds.items(), key=lambda kv: -kv[1][1])[:args.top]:
        print(f"{name:<40s} {ms:10.1f} ms {e:10.1f} ms {per_day(e)} {100 * e / total_est:5.1f}%  {count:6d} roots {hits:10d} hits")

    print("\n== Roots ==")
    for r in sorted(roots, key=lambda r: -est(r, k))[:args.top]:
        flush = sum(c.ms for c in r.children if c.name == "UpdateModifiers")
        e = est(r, k)
        print(f"{r.name:<74.74s} {r.ms:8.1f} ms est {e:8.1f} ms {per_day(e)} {r.hits:9d} hits {1000 * e / max(r.hits, 1):8.1f} us/hit"
              + (f"  flush {flush:.0f}" if flush else ""))

    print("\n== Keywords by self time (all trees) ==")
    words = collections.defaultdict(lambda: [0.0, 0])
    for r in roots:
        for n in walk(r):
            if n is r:
                continue
            w = words[n.name]
            w[0] += max(0.0, n.self_ms - k * sum(c.hits for c in n.children))
            w[1] += n.hits
    for name, (ms, hits) in sorted(words.items(), key=lambda kv: -kv[1][0])[:args.top]:
        print(f"{name:<60.60s} {ms:10.1f} ms {per_day(ms)} {hits:11d} hits {1000 * ms / max(hits, 1):8.2f} us/hit")

    print("\n== Nested script objects by inclusive time (outermost occurrence only) ==")
    nested = collections.defaultdict(lambda: [0.0, 0])
    for r in roots:
        for n in walk(r):
            if n is r or "." not in n.name:
                continue
            a, inner = n.parent, False
            while a is not None and a is not r:
                inner |= a.name == n.name
                a = a.parent
            if not inner:
                nested[n.name][0] += est(n, k)
                nested[n.name][1] += n.hits
    for name, (ms, hits) in sorted(nested.items(), key=lambda kv: -kv[1][0])[:args.top]:
        print(f"{name:<80.80s} {ms:10.1f} ms {per_day(ms)} {hits:10d} hits")


if __name__ == "__main__":
    sys.exit(main())
