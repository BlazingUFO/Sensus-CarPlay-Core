#!/usr/bin/env python3
"""Lists what a test program can run, one a line, read from its source without starting it: new tests are picked up by themselves.

  python tools/items.py names <file.py> <NAME>      the texts in that list or tuple, and those added to it with +=
  python tools/items.py these <word> ...            just those
  python tools/items.py stories <run.py>            Android Auto's stories, for both processors: "A9 1" """
import ast
import sys


def value(node, known):
    """literals, + of lists, [*range(a, b)] and [s + "_x" for s in (...)]"""
    if isinstance(node, (ast.List, ast.Tuple)):
        out = []
        for e in node.elts:
            out += value(e.value, known) if isinstance(e, ast.Starred) else [value(e, known)]
        return out
    if isinstance(node, ast.Call) and getattr(node.func, "id", "") == "range":
        return list(range(*(value(a, known) for a in node.args)))
    if isinstance(node, ast.BinOp) and isinstance(node.op, ast.Add):
        return value(node.left, known) + value(node.right, known)
    if isinstance(node, ast.ListComp) and len(node.generators) == 1 and not node.generators[0].ifs:
        g = node.generators[0]
        return [value(node.elt, dict(known, **{g.target.id: v})) for v in value(g.iter, known)]
    if isinstance(node, ast.Name) and node.id in known:
        return known[node.id]
    return ast.literal_eval(node)


def names(path, name):
    with open(path, encoding="utf-8") as f:
        tree = ast.parse(f.read())
    known = {}
    for n in tree.body:
        if isinstance(n, ast.Assign) and [getattr(t, "id", "") for t in n.targets] == [name]:
            known[name] = list(value(n.value, known))
        elif isinstance(n, ast.AugAssign) and getattr(n.target, "id", "") == name:
            known[name] = known[name] + list(value(n.value, known))
    if not known.get(name):
        sys.exit("%s has no list %s that can be read" % (path, name))
    return known[name]


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 3 and a[0] == "names": print(*names(a[1], a[2]), sep="\n")
    elif len(a) > 1 and a[0] == "these": print(*a[1:], sep="\n")
    elif len(a) == 2 and a[0] == "stories": print(*("%s %s" % (cpu, i) for i in names(a[1], "STORIES") for cpu in ("A9", "A15")), sep="\n")
    else: sys.exit(__doc__)
