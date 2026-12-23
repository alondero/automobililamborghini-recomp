"""Evidence tools must detect drift without changing the inspected checkout."""
import json
import re
from pathlib import Path
import subprocess
import tempfile
import tomllib
import unittest

from scripts.gen_mod_pool_trace import SITES, reset_calls, summarize_run, trace_config
from tools.verify_dependency_trees import recorded_pin, verify_dependency


class DependencyTreeTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="lambo-evidence-test-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.repo = self.root / "dependency"
        self.git("init", "-q", str(self.repo), cwd=self.root)
        self.git("config", "user.name", "Fixture")
        self.git("config", "user.email", "fixture@example.invalid")
        self.git("config", "core.autocrlf", "false")
        (self.repo / "base.txt").write_bytes(b"base\n")
        self.git("add", ".")
        self.git("-c", "commit.gpgsign=false", "commit", "-qm", "base")
        self.pin = self.git("rev-parse", "HEAD").decode().strip()
        self.patch = self.root / "change.patch"
        self.patch.write_text(
            "diff --git a/base.txt b/base.txt\n--- a/base.txt\n+++ b/base.txt\n"
            "@@ -1 +1 @@\n-base\n+patched\n"
            "diff --git a/new.h b/new.h\nnew file mode 100644\n"
            "--- /dev/null\n+++ b/new.h\n@@ -0,0 +1 @@\n+header\n",
            encoding="utf-8", newline="\n")
        self.git("apply", str(self.patch))

    def git(self, *args, cwd=None):
        return subprocess.check_output(["git", *args], cwd=cwd or self.repo, stderr=subprocess.PIPE)

    def test_patch_created_untracked_file_matches_and_real_index_is_untouched(self):
        index = self.repo / ".git/index"
        before = index.read_bytes()
        report = verify_dependency(self.repo, [self.patch], self.pin)
        self.assertTrue(report["worktree_matches"])
        self.assertEqual(index.read_bytes(), before)
        self.assertEqual((self.repo / "base.txt").read_bytes(), b"patched\n")
        self.assertEqual((self.repo / "new.h").read_bytes(), b"header\n")
        self.assertEqual(self.git("ls-files", "--others", "--exclude-standard").strip(), b"new.h")

    def test_extra_tracked_and_untracked_edits_are_detected_without_resetting_them(self):
        for name in ("base.txt", "extra.h"):
            with self.subTest(name=name):
                path = self.repo / name
                path.write_bytes(b"unpublished\n")
                self.assertFalse(verify_dependency(self.repo, [self.patch], self.pin)["worktree_matches"])
                self.assertEqual(path.read_bytes(), b"unpublished\n")
                if name == "base.txt":
                    path.write_bytes(b"patched\n")

    def test_missing_checkout_is_an_error(self):
        with self.assertRaisesRegex(ValueError, "not initialized"):
            verify_dependency(self.root / "missing", [self.patch], self.pin)

    def commit_link(self, parent, name, pin):
        self.git("init", "-q", str(parent), cwd=self.root)
        self.git("config", "user.name", "Fixture", cwd=parent)
        self.git("config", "user.email", "fixture@example.invalid", cwd=parent)
        self.git("update-index", "--add", "--cacheinfo", f"160000,{pin},{name}", cwd=parent)
        self.git("-c", "commit.gpgsign=false", "commit", "-qm", "record gitlink", cwd=parent)

    def test_wrong_parent_gitlink_is_rejected_even_when_the_patch_tree_matches(self):
        self.commit_link(self.root, "dependency", self.pin)
        self.git("-c", "commit.gpgsign=false", "commit", "--allow-empty", "-qm", "wrong checkout")
        pin = recorded_pin(self.root, "dependency")
        self.assertEqual(pin, self.pin)
        before = (self.repo / ".git/index").read_bytes()
        with self.assertRaisesRegex(ValueError, "differs from recorded gitlink"):
            verify_dependency(self.repo, [self.patch], pin)
        self.assertEqual((self.repo / ".git/index").read_bytes(), before)

    def nested_links(self):
        # The existing fixture repository becomes the parent of a synthetic
        # nested gitlink, mirroring top-level -> rt64 -> Plume.
        nested = self.repo / "nested"
        self.git("init", "-q", str(nested))
        self.git("config", "user.name", "Fixture", cwd=nested)
        self.git("config", "user.email", "fixture@example.invalid", cwd=nested)
        self.git("-c", "commit.gpgsign=false", "commit", "--allow-empty", "-qm", "nested pin", cwd=nested)
        nested_pin = self.git("rev-parse", "HEAD", cwd=nested).decode().strip()
        self.commit_link(self.repo, "nested", nested_pin)
        parent_pin = self.git("rev-parse", "HEAD").decode().strip()
        self.commit_link(self.root, "dependency", parent_pin)
        return nested, nested_pin

    def test_nested_pin_comes_from_the_recorded_parent_tree(self):
        nested, pin = self.nested_links()
        self.assertEqual(recorded_pin(self.root, "dependency/nested"), pin)
        self.assertTrue(verify_dependency(nested, [], pin)["worktree_matches"])
        self.git("-c", "commit.gpgsign=false", "commit", "--allow-empty", "-qm", "nested drift", cwd=nested)
        with self.assertRaisesRegex(ValueError, "differs from recorded gitlink"):
            verify_dependency(nested, [], recorded_pin(self.root, "dependency/nested"))

    def test_drifted_parent_cannot_supply_a_nested_pin(self):
        self.nested_links()
        self.git("-c", "commit.gpgsign=false", "commit", "--allow-empty", "-qm", "parent drift")
        with self.assertRaisesRegex(ValueError, "differs from recorded gitlink"):
            recorded_pin(self.root, "dependency/nested")


class PoolDiagnosticTests(unittest.TestCase):
    def guest_build(self, folder, names):
        """A config and generated C shaped like the build's, with one reset call for each name."""
        source = Path(folder) / "recompile.toml"
        source.write_text(f"[input]\noutput_func_path = {json.dumps(Path(folder).as_posix())}\n", encoding="utf-8")
        (Path(folder) / "guest_patches.c").write_text("".join(
            f"RECOMP_FUNC void {name}(uint8_t* rdram, recomp_context* ctx) {{\n"
            f"    // 0x{0x80801000 + 16 * index:08X}: jal         0x80801F00\n"
            f"    // 0x{0x80801004 + 16 * index:08X}: sh          $zero, 0x0($at)\n"
            "    MEM_H(0X0, ctx->r1) = 0;\n    func_80011710(rdram, ctx);\n}\n"
            for index, name in enumerate(names)), encoding="utf-8")
        return source

    def test_config_adds_one_hook_before_each_audited_reset(self):
        with tempfile.TemporaryDirectory() as folder:
            source = self.guest_build(folder, SITES.values())
            before = source.read_text(encoding="utf-8")
            generated = tomllib.loads(trace_config(source))
            self.assertEqual(generated["input"], tomllib.loads(before)["input"])
            hooks = generated["patches"]["hook"]
            self.assertEqual([hook["func"] for hook in hooks], list(SITES.values()))
            self.assertEqual([hook["before_vram"] for hook in hooks], [0x80801000, 0x80801010, 0x80801020])
            self.assertEqual([int(re.search(r"caller=(0x[0-9a-f]+)", hook["text"])[1], 16) for hook in hooks],
                             list(SITES))
            self.assertEqual(source.read_text(encoding="utf-8"), before)

    def test_a_missing_or_new_reset_caller_stops_the_trace(self):
        for names in (list(SITES.values())[:2], [*SITES.values(), "func_80038D6C"]):
            with self.subTest(names=names), tempfile.TemporaryDirectory() as folder:
                source = self.guest_build(folder, names)
                self.assertEqual(set(reset_calls((Path(folder) / "guest_patches.c").read_text())), set(names))
                with self.assertRaisesRegex(ValueError, "each audited caller"):
                    trace_config(source)

    def test_successful_gameplay_without_diagnostic_markers_cannot_be_count_evidence(self):
        with tempfile.TemporaryDirectory() as temporary:
            artifact = Path(temporary)
            (artifact / "runner-result.json").write_text(json.dumps({
                "outcome": "passed", "scenario": "mod-pool-callers"}), encoding="utf-8")
            (artifact / "harness-result.json").write_text(json.dumps({
                "exit_code": 0, "outcome": "passed", "replay": {"complete": True}}), encoding="utf-8")
            (artifact / "stdout.log").write_text("ordinary game run\n", encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "diagnostic build"):
                summarize_run(artifact)


if __name__ == "__main__":
    unittest.main()
