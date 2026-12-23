"""Expand the shared guest names, so a test can read guest C by recomp symbol.

A service that many guest sources call has a readable name in
guest/guest_globals.h, `#define play_sound func_80066F84`. The evidence records
the recomp's own symbols, and so do the entries in the source."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]


def service_names():
    """Readable name to recomp symbol, for each shared service."""
    text = (ROOT / "guest/guest_globals.h").read_text(encoding="utf-8")
    return dict(re.findall(r"^#define (\w+) (func_[0-9A-F]{8})\b", text, re.MULTILINE))


def expand_services(text):
    names = service_names()
    return re.sub(r"\b(?:" + "|".join(names) + r")\b", lambda match: names[match[0]], text)


def guest_source(path):
    """The text of a guest source or header with every shared service expanded."""
    return expand_services((ROOT / path).read_text(encoding="utf-8"))
