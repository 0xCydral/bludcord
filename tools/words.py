"""Reads the texts in Krew's sources. `python tools/words.py` fails when a text has no Spanish, when the values in both differ, or when a text
is shown without going through the table (apps/krew/words/es.txt). `python tools/words.py --write` makes apps/krew/words/table.blood of it."""
import os, re, sys

TOP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APP = os.path.join(TOP, "apps", "krew")


class Text:
    """One literal: where it stands, what is in it, and in which function."""

    def __init__(self, file, line, start, end, body, parts, place, inside):
        self.file, self.line, self.start, self.end, self.body, self.parts, self.place, self.inside = file, line, start, end, body, parts, place, inside


def literals(src, at=0, end=None, inside=0):
    """Every string literal as (start, end, parts, depth): parts are texts and ("$", expression) in turn. Those within `${}` come too."""
    out, i, end = [], at, len(src) if end is None else end
    while i < end:
        c = src[i]
        if c == "/" and src.startswith("//", i):
            i = src.find("\n", i)
            if i < 0:
                break
        elif c == "'" and re.match(r"'(\\.[^']*|[^'\\])'", src[i:i + 12]):
            i += re.match(r"'(\\.[^']*|[^'\\])'", src[i:i + 12]).end()
        elif c == '"':
            start, i, parts, now = i, i + 1, [], ""
            while src[i] != '"':
                if src[i] == "\\":
                    now += src[i:i + 2]
                    i += 2
                elif src.startswith("$$", i):
                    now += "$$"
                    i += 2
                elif src.startswith("${", i):
                    begin, depth, i = i + 2, 1, i + 2
                    while depth:
                        if src[i] == '"':
                            i = string_end(src, i)
                            continue
                        depth += {"{": 1, "}": -1}.get(src[i], 0)
                        i += 1
                    parts += [now, ("$", src[begin:i - 1])]
                    now = ""
                    out += literals(src, begin, i - 1, inside + 1)
                elif src[i] == "$" and re.match(r"[a-z_]", src[i + 1:i + 2]):
                    name = re.match(r"[A-Za-z_0-9]+", src[i + 1:]).group()
                    parts += [now, ("$", name)]
                    now = ""
                    i += 1 + len(name)
                else:
                    now += src[i]
                    i += 1
            i += 1
            parts.append(now)
            out.append((start, i, parts, inside))
        else:
            i += 1
    return out


def string_end(src, i):
    i += 1
    while src[i] != '"':
        if src[i] == "\\":
            i += 2
        elif src.startswith("${", i):
            depth, i = 1, i + 2
            while depth:
                if src[i] == '"':
                    i = string_end(src, i)
                    continue
                depth += {"{": 1, "}": -1}.get(src[i], 0)
                i += 1
        else:
            i += 1
    return i + 1


HEAD = re.compile(r"^(?:pub |priv )?(fn|const|test|struct|enum) +(\"[^\"]*\"|[A-Za-z_0-9.]+)", re.M)


def places(src):
    """Where each function, constant or test begins: (start, kind, name, its first line)."""
    out = []
    for m in HEAD.finditer(src):
        stop = src.find("\n", m.end())
        head = src[m.start():stop]
        out.append((m.start(), m.group(1), m.group(2), head))
    return out


def sources():
    for folder, _, names in os.walk(APP):
        for n in sorted(names):
            if n.endswith(".blood") and n != "package.blood":
                yield os.path.relpath(os.path.join(folder, n), APP).replace("\\", "/")


def read(name):
    with open(os.path.join(APP, name), encoding="utf-8", newline="") as f:
        return f.read()


def texts(name, src=None):
    src = read(name) if src is None else src
    heads = places(src)
    out = []
    for start, end, parts, inside in literals(src):
        place = [h for h in heads if h[0] <= start]
        place = place[-1] if place else (0, "", "", "")
        body = "".join(p if isinstance(p, str) else "\x00" for p in parts)
        out.append(Text(name, src.count("\n", 0, start) + 1, start, end, body, parts, place, inside))
    return out
