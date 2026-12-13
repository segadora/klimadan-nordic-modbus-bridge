"""Minimal S-expression reader/writer for KiCad files (no dependencies).

Lists are Python lists; atoms are `Sym` (bare words) or `str` (quoted strings) or
numbers. Only what the generators need: KiCad files round-trip through it.
"""


class Sym(str):
    """A bare (unquoted) atom such as `symbol`, `yes` or `left`."""


def parse(text):
    pos = 0
    n = len(text)

    def skip():
        nonlocal pos
        while pos < n and text[pos] in " \t\r\n":
            pos += 1

    def atom():
        nonlocal pos
        if text[pos] == '"':
            pos += 1
            out = []
            while text[pos] != '"':
                if text[pos] == "\\":
                    pos += 1
                    out.append({"n": "\n", "t": "\t"}.get(text[pos], text[pos]))
                else:
                    out.append(text[pos])
                pos += 1
            pos += 1
            return "".join(out)
        start = pos
        while pos < n and text[pos] not in ' \t\r\n()"':
            pos += 1
        word = text[start:pos]
        try:
            return int(word)
        except ValueError:
            pass
        try:
            return float(word)
        except ValueError:
            return Sym(word)

    def node():
        nonlocal pos
        skip()
        if text[pos] == "(":
            pos += 1
            items = []
            while True:
                skip()
                if text[pos] == ")":
                    pos += 1
                    return items
                items.append(node())
        return atom()

    return node()


def _fmt_atom(a):
    if isinstance(a, Sym):
        return str(a)
    if isinstance(a, str):
        return '"' + a.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n") + '"'
    if isinstance(a, bool):
        return "yes" if a else "no"
    if isinstance(a, float):
        s = f"{a:.4f}".rstrip("0").rstrip(".")
        return "0" if s in ("-0", "") else s
    return str(a)


def dump(node, indent=0):
    """Serialise in KiCad's style: short lists on one line, others nested with tabs."""
    if not isinstance(node, list):
        return _fmt_atom(node)
    if not any(isinstance(x, list) for x in node):
        return "(" + " ".join(_fmt_atom(x) for x in node) + ")"
    tab = "\t" * (indent + 1)
    head = []
    rest = []
    for x in node:
        if isinstance(x, list) or rest:
            rest.append(x)
        else:
            head.append(x)
    out = "(" + " ".join(_fmt_atom(x) for x in head)
    for x in rest:
        out += "\n" + tab + dump(x, indent + 1)
    return out + "\n" + "\t" * indent + ")"


def find(node, key):
    """First child list whose head is `key`."""
    for x in node:
        if isinstance(x, list) and x and x[0] == key:
            return x
    return None


def find_all(node, key):
    return [x for x in node if isinstance(x, list) and x and x[0] == key]
