"""Isolate compiled guest roots and their local helpers for a parity harness.

The full generated translation unit intentionally contains all patches. Focused
tests must not supply fake services for unrelated patches. This selects complete
generated definitions without rewriting instructions or editing generated files
in place; direct calls to ROM/host services remain supplied by each harness.
A harness that stands in for another guest replacement names it with
`--service NAME`, which keeps that compiled body and its helpers out. Every other
replacement in decompilation.toml is a service unless it is a root.
"""
from pathlib import Path
import re
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from guest_replacements import replaced_symbols  # noqa: E402


def extract(source, output, roots, services=()):
    text = Path(source).read_text(encoding="utf-8")
    matches = list(re.finditer(r"^RECOMP_FUNC void (\w+)\(.*?(?=^RECOMP_FUNC void |\Z)",
                              text, re.MULTILINE | re.DOTALL))
    functions = {match[1]: match[0] for match in matches}
    if len(functions) != len(matches) or not matches:
        raise ValueError("Missing or duplicate guest definitions")
    missing = set(roots) - functions.keys()
    if missing:
        raise ValueError(f"Missing guest roots: {sorted(missing)}")
    services = set(services)
    if services & set(roots):
        raise ValueError(f"Guest function is both a root and a service: {sorted(services & set(roots))}")
    selected = set(roots)
    pending = list(roots)
    while pending:
        function = pending.pop()
        calls = (set(re.findall(r"\b(\w+)\s*\(", functions[function])) & functions.keys()) - services
        for callee in calls - selected:
            selected.add(callee)
            pending.append(callee)
    header = text[:matches[0].start()]
    Path(output).write_text(header + "\n".join(body for name, body in functions.items() if name in selected),
                            encoding="utf-8")


def parse(arguments):
    roots, services = [], []
    names = iter(arguments)
    for name in names:
        if name == "--service":
            services.append(next(names))
        else:
            roots.append(name)
    return roots, services


if __name__ == "__main__":
    roots, services = parse(sys.argv[3:])
    extract(sys.argv[1], sys.argv[2], roots, services + [n for n in replaced_symbols() if n not in roots])
