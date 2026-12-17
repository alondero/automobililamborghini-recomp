"""Small source-text helpers for structural tests that cannot build a fixture.

The helpers understand C-family comments, ordinary strings/characters and C++ raw
strings so braces, parentheses and tokens inside comments or literals do not
confuse brace matching or token assertions.
"""

import re

_NON_CODE = re.compile(
    r'//[^\n]*'
    r'|/\*.*?\*/'
    r'|R"(?P<delimiter>[^ ()\\\t\r\n]{0,16})\(.*?\)(?P=delimiter)"'
    r'|"(?:\\.|[^"\\])*"'
    r"|\'(?:\\.|[^\'\\])*\'",
    re.DOTALL,
)


def _blank(text):
    return re.sub(r"[^\n]", " ", text)


def strip_non_code(source):
    """Replace comments and string/character literals with spaces, keeping newlines."""
    return _NON_CODE.sub(lambda match: _blank(match.group(0)), source)


def strip_comments(source):
    """Replace comments with spaces while keeping string/character literals."""
    def replace(match):
        token = match.group(0)
        if token.startswith("//") or token.startswith("/*"):
            return _blank(token)
        return token

    return _NON_CODE.sub(replace, source)


def function_body(source, signature, *, keep_strings=False):
    """Return the body of the function whose signature appears in source.

    The body excludes the outer braces. Braces are matched on comment- and
    literal-stripped text, but the returned slice comes from source when
    keep_strings is requested (with comments removed).
    """
    code = strip_non_code(source)
    start = code.index(signature)
    opening = code.index("{", start)
    depth = 0
    for index in range(opening, len(code)):
        char = code[index]
        if char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                text = strip_comments(source) if keep_strings else code
                return text[opening + 1:index]
    raise AssertionError(f"unterminated function: {signature}")


def method_body(source, pattern, flags=re.DOTALL, *, keep_strings=False):
    """Return the body of the first method whose opening pattern matches."""
    code = strip_non_code(source)
    match = re.search(pattern, code, flags)
    if match is None:
        raise AssertionError(f"missing method matching: {pattern}")
    opening = code.index("{", match.end() - 1)
    depth = 0
    for index in range(opening, len(code)):
        char = code[index]
        if char == "{":
            depth += 1
        elif char == "}":
            depth -= 1
            if depth == 0:
                text = strip_comments(source) if keep_strings else code
                return text[opening + 1:index]
    raise AssertionError(f"unterminated method matching: {pattern}")
