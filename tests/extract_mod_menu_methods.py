"""Compile the patched ModMenu entry points against the host test's UI fakes.

The full widget needs a renderer. Keep the real refresh, selection, list-build,
update and built-in-state bodies so the host test exercises them without
creating an RmlUi context.
"""

import re
import sys
from pathlib import Path


CPP_NON_CODE = re.compile(
    r'//[^\n]*|/\*.*?\*/|R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})\(.*?\)(?P=delimiter)"'
    r'|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'',
    re.DOTALL,
)


def _extract_at(source, start):
    code = CPP_NON_CODE.sub(lambda match: " " * len(match.group()), source)
    opening = code.index("{", start)
    depth = 0
    for end in range(opening, len(code)):
        depth += (code[end] == "{") - (code[end] == "}")
        if depth == 0:
            return source[start:end + 1]
    raise ValueError("Unterminated extracted function or method")


def extract_method(source, name):
    # Preserve offsets into the original text, but ignore braces and method
    # signatures in comments, character literals, normal strings and raw strings.
    code = CPP_NON_CODE.sub(lambda match: " " * len(match.group()), source)
    signature = f"void ModMenu::{name}("
    return _extract_at(source, code.index(signature))


def extract_function(source, name, return_type="void"):
    code = CPP_NON_CODE.sub(lambda match: " " * len(match.group()), source)
    signature = f"{return_type} {name}("
    return _extract_at(source, code.index(signature))


if __name__ == "__main__":
    source = Path(sys.argv[1]).read_text(encoding="utf-8-sig")
    functions = [extract_function(source, "toggle_notice_for_mod", "static std::string")]
    functions.extend(
        extract_method(source, name)
        for name in ("refresh_mods", "mod_selected", "process_event", "create_mod_list")
    )
    functions.append(extract_function(source, "refresh_builtin_mod_states"))
    Path(sys.argv[2]).write_text("\n".join(functions), encoding="utf-8")
