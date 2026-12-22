import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CALLER = (ROOT / ".github/workflows/rom-pr.yml").read_text(encoding="utf-8")
BUILD = (ROOT / ".github/workflows/rom-pr-build.yml").read_text(encoding="utf-8")


class RomPullRequestCiTests(unittest.TestCase):
    def test_trigger_is_one_github_allows_on_public_repositories(self):
        # GitHub's default Actions policy blocks pull_request_target on public
        # repositories. The run then ends in startup_failure with no jobs.
        self.assertIn("\non:\n  pull_request:\n", CALLER)
        self.assertNotIn("\n  pull_request_target:", CALLER)
        self.assertNotIn("\n  workflow_run:", CALLER)
        self.assertNotIn("allow-unsafe-pr-checkout", CALLER + BUILD)

    def test_only_same_repository_pull_requests_reach_the_rom_build(self):
        self.assertEqual(CALLER.count("uses: ./.github/workflows/rom-pr-build.yml"), 1)
        self.assertEqual(CALLER.count("    if: github.event.pull_request.head.repo.full_name == github.repository\n"), 1)
        self.assertNotIn("fork-gate:", CALLER)
        self.assertNotIn("ROM_PR_APPROVAL_CONFIGURED", CALLER)
        self.assertIn("cancel-in-progress: true", CALLER)

    def test_caller_passes_only_the_rom_token_and_minimal_permissions(self):
        self.assertNotIn("secrets: inherit", CALLER)
        self.assertEqual(CALLER.count("${{ secrets."), 1)
        self.assertIn("ROM_ASSETS_PAT: ${{ secrets.ROM_ASSETS_PAT }}", CALLER)
        self.assertIn("\npermissions:\n  contents: read\n\n", CALLER)
        self.assertEqual(CALLER.count(": write"), 1)
        self.assertEqual(CALLER.count("pull-requests: write"), 1)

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
        self.assertLess(BUILD.index("python tools/run_host_tests.py --allow-skip"),
                        BUILD.index("- name: Remove ROM before packaging"))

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
        # GitHub answers 403 when a token with only "issues: write" comments on a
        # pull request, even though the endpoint is under /issues/.
        self.assertEqual(BUILD.count(": write"), 1)
        self.assertEqual(BUILD.count("pull-requests: write"), 1)
        self.assertIn("retention-days: 7", BUILD)


if __name__ == "__main__":
    unittest.main()
