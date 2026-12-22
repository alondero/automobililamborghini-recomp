"""Copy named functions out of the generated USA ROM code for a focused test.

The test supplies every service that the chosen functions call. The output holds
ROM-derived code: it belongs in the build directory and never in git.
"""
from pathlib import Path
import re
import sys


def extract(source, output, wanted):
    found = {}
    for path in sorted(Path(source).glob("funcs_*.c")):
        for match in re.finditer(r"^RECOMP_FUNC void (\w+)\(.*?(?=^RECOMP_FUNC void |\Z)",
                                 path.read_text(encoding="utf-8"), re.MULTILINE | re.DOTALL):
            if match[1] not in wanted:
                continue
            if match[1] in found:
                raise RuntimeError(f"Duplicate function: {match[1]}")
            found[match[1]] = match[0]
    if missing := set(wanted) - found.keys():
        raise RuntimeError(f"Missing functions: {sorted(missing)}")
    Path(output).parent.mkdir(parents=True, exist_ok=True)
    Path(output).write_text('#include "recomp.h"\n#include "funcs.h"\n' + "\n".join(found.values()), encoding="utf-8")


if __name__ == "__main__":
    extract(sys.argv[1], sys.argv[2], sys.argv[3:])
