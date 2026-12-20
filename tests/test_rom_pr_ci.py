import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CALLER = (ROOT / ".github/workflows/rom-pr.yml").read_text(encoding="utf-8")
BUILD = (ROOT / ".github/workflows/rom-pr-build.yml").read_text(encoding="utf-8")


class RomPullRequestCiTests(unittest.TestCase):
    def test_internal_and_fork_paths_have_the_required_gate_shape(self):
        self.assertIn("pull_request_target:", CALLER)
        self.assertIn("cancel-in-progress: true", CALLER)
        self.assertIn("internal-gate:", CALLER)
        self.assertIn("fork-gate:", CALLER)
        self.assertIn("environment: rom-pr-approval", CALLER)
        self.assertIn("vars.ROM_PR_APPROVAL_CONFIGURED", CALLER)
        self.assertIn("Configure required reviewers", CALLER)
        self.assertIn("actions: read", CALLER)
        self.assertIn('select(.type == "required_reviewers")', CALLER)
        self.assertIn("refusing fork ROM validation", CALLER)
        self.assertEqual(CALLER.count("uses: ./.github/workflows/rom-pr-build.yml"), 2)
        self.assertNotIn("secrets: inherit", CALLER)
        self.assertEqual(CALLER.count("ROM_ASSETS_PAT: ${{ secrets.ROM_ASSETS_PAT }}"), 2)
        self.assertEqual(CALLER.count("issues: write"), 3)
        self.assertIn("github.event.pull_request.head.repo.full_name == github.repository", CALLER)
        self.assertIn("github.event.pull_request.head.repo.full_name != github.repository && vars.ROM_PR_APPROVAL_CONFIGURED == 'true'", CALLER)

    def test_build_pins_the_reviewed_head_and_uses_the_private_rom_only_for_validation(self):
        self.assertIn("repository: ${{ github.event.pull_request.head.repo.full_name }}", BUILD)
        self.assertIn("ref: ${{ github.event.pull_request.head.sha }}", BUILD)
        self.assertIn("repository: ${{ vars.ROM_ASSETS_REPO }}", BUILD)
        self.assertIn("token: ${{ secrets.ROM_ASSETS_PAT }}", BUILD)
        self.assertIn("ROM_ASSETS_PAT:\n        required: true", BUILD)
        self.assertIn("rm -rf rom-assets", BUILD)
        self.assertEqual(BUILD.count("persist-credentials: false"), 2)
        self.assertIn("bash build.sh", BUILD)
        self.assertIn("python tools/run_runtime_acceptance.py --headless", BUILD)

    def test_raw_rom_is_removed_and_scanned_before_any_artifact_upload(self):
        remove = BUILD.index("- name: Remove ROM before packaging")
        package = BUILD.index("- name: Package Linux validation build")
        scan = BUILD.index("Packaging aborted — raw ROM entered the validation artifact.")
        upload = BUILD.index("- name: Upload validation artifact")
        self.assertLess(remove, package)
        self.assertLess(package, scan)
        self.assertLess(scan, upload)
        self.assertIn('test ! -e "$ROM_FILENAME"', BUILD)
        self.assertIn("if-no-files-found: error", BUILD)

    def test_success_posts_a_stable_nightly_link_comment(self):
        self.assertIn("https://nightly.link/${REPOSITORY}/actions/runs/${RUN_ID}/lamborghini-recomp-pr-linux-x64.zip", BUILD)
        self.assertIn("<!-- rom-pr-artifact -->", BUILD)
        self.assertIn("--method PATCH", BUILD)
        self.assertIn('contains("<!-- rom-pr-artifact -->")', BUILD)
        self.assertIn("--paginate --jq", BUILD)
        self.assertIn("| head -n 1", BUILD)
        self.assertNotIn("--slurp", BUILD)
        self.assertIn("needs: build-linux", BUILD)
        self.assertIn("issues: write", BUILD)
        self.assertIn("retention-days: 7", BUILD)


if __name__ == "__main__":
    unittest.main()
