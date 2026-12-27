"""Replay the port's patched dependency sources for ROM-free host fixtures."""
import io
import subprocess
import tarfile
from pathlib import Path
from tools.apply_patches import load_series

ROOT = Path(__file__).resolve().parents[1]
PLUME = ROOT / "lib/rt64/src/contrib/plume"


def method(source, signature):
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 1
    end = opening + 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]


def patched_file(submodule, path, tree):
    """Return a pinned submodule file with every port patch that edits it.

    Plume replays its series from patches/series.txt, with every platform's
    entries in series order. Other fixtures use number order for their
    independent file hunks. Application is strict, so whitespace drift is an
    error.
    """
    # Replay the same source as the build without mutating the user's checkout.
    target = Path(tree) / path
    target.parent.mkdir(parents=True, exist_ok=True)
    exists = subprocess.check_output(["git", "ls-tree", "--name-only", "HEAD", "--", path], cwd=submodule)
    if exists:
        source = subprocess.check_output(["git", "show", f"HEAD:{path}"], cwd=submodule, text=True)
        target.write_bytes(source.encode("utf-8"))
    else:
        # Some fixture callers are introduced by the checked-in patch series.
        target.unlink(missing_ok=True)
    if submodule.resolve() == PLUME.resolve():
        patches = [entry.patch for entry in load_series(ROOT)
                   if entry.directory == "lib/rt64/src/contrib/plume"]
    else:
        patches = sorted((ROOT / "patches").glob("*.patch"))
    for patch in patches:
        if f"+++ b/{path}\n" in patch.read_text(encoding="utf-8"):
            command = ["git", "apply", f"--include={path}", str(patch)]
            result = subprocess.run(command, cwd=tree, capture_output=True, text=True)
            if result.returncode:
                raise RuntimeError(f"Patch replay exited {result.returncode}: {subprocess.list2cmdline(command)}\n"
                                   f"stdout:\n{result.stdout}\nstderr:\n{result.stderr}")
    return target.read_text(encoding="utf-8")


def patched_rt64_shaders(tree):
    """Write RT64's shader sources, with the port's series applied, to tree/src."""
    rt64 = ROOT / "lib/rt64"
    folders = ("src/shaders", "src/shared")
    archive = subprocess.run(["git", "archive", "--format=tar", "HEAD", *folders],
                             cwd=rt64, check=True, capture_output=True).stdout
    with tarfile.open(fileobj=io.BytesIO(archive)) as files:
        files.extractall(tree, filter="data")
    includes = [f"--include={folder}/*" for folder in folders]
    for entry in load_series(ROOT):
        text = entry.patch.read_text(encoding="utf-8")
        if entry.directory == "lib/rt64" and any(f"+++ b/{folder}/" in text for folder in folders):
            subprocess.run(["git", "apply", *includes, str(entry.patch)], cwd=tree, check=True, capture_output=True)
    return Path(tree) / "src"


def patched_plume_vulkan(tree):
    return patched_file(PLUME, "plume_vulkan.cpp", tree)
