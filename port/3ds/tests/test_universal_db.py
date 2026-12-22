#!/usr/bin/env python3

import contextlib
import copy
import importlib.util
import io
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import textwrap
import unittest

ROOT = Path(__file__).resolve().parents[3]
MANIFEST_PATH = ROOT / "port" / "3ds" / "unistore" / "universal-db.json"
VERSION_PATH = ROOT / "port" / "3ds" / "VERSION"
CMAKE_PATH = ROOT / "port" / "3ds" / "CMakeLists.txt"
RELEASE_WORKFLOW_PATH = ROOT / ".github" / "workflows" / "release.yml"


def load(name, path):
    """Load a Python tool module from an explicit file path."""
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


validator = load("validate_universal_db", ROOT / "port" / "3ds" / "tools" / "validate-universal-db.py")


def run_validator(*arguments):
    """Run validate-universal-db.py CLI entry point and capture stdout and stderr."""
    out, err = io.StringIO(), io.StringIO()
    with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
        code = validator.main([str(item) for item in arguments])
    return code, out.getvalue(), err.getvalue()


class UniversalDbManifestTests(unittest.TestCase):
    """Verify the Universal-DB manifest, validator CLI, and release workflow alignment."""

    def setUp(self):
        self.manifest = json.loads(MANIFEST_PATH.read_text(encoding="utf-8"))
        self.temporary = tempfile.TemporaryDirectory(prefix="universal-db-")
        self.addCleanup(self.temporary.cleanup)
        self.tmp_dir = Path(self.temporary.name)

    def _write_temp_manifest(self, data, name="universal-db.json"):
        path = self.tmp_dir / name
        path.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        return path

    def test_committed_manifest_passes_validator_cli(self):
        for args in ((), ("--check",)):
            code, out, err = run_validator(*args)
            self.assertEqual((code, err), (0, ""))
            self.assertIn("OK:", out)

    def test_manifest_metadata_and_unique_id_match_repository(self):
        cmake_unique_id = validator.read_cmake_unique_id(CMAKE_PATH)
        self.assertEqual(cmake_unique_id, 0xF8A5A)
        self.assertEqual(cmake_unique_id, 1018458)
        self.assertEqual(self.manifest["unique_ids"], [1018458])
        self.assertEqual(self.manifest["github"], "haritos90/gta-sa-3ds")
        self.assertEqual(self.manifest["systems"], ["3DS"])
        self.assertEqual(self.manifest["categories"], ["game"])
        self.assertIs(self.manifest["prerelease"], True)
        self.assertEqual(self.manifest["license"], "gpl-3.0")
        self.assertEqual(
            self.manifest["icon"],
            "https://raw.githubusercontent.com/haritos90/gta-sa-3ds/main/port/3ds/packaging/icon.png",
        )
        self.assertEqual(
            self.manifest["image"],
            "https://raw.githubusercontent.com/haritos90/gta-sa-3ds/main/port/3ds/packaging/banner.png",
        )
        self.assertTrue((ROOT / "port" / "3ds" / "packaging" / "icon.png").is_file())
        self.assertTrue((ROOT / "port" / "3ds" / "packaging" / "banner.png").is_file())
        self.assertNotIn(".3dsx", json.dumps(self.manifest).lower())

        preinstall = self.manifest["preinstall_message"]
        self.assertIn("New Nintendo 3DS", preinstall)
        self.assertIn("sdmc:/3ds/gtasa/", preinstall)
        self.assertIn("texcache-convert", preinstall)
        self.assertIn("8.4-14 HOURS ON HARDWARE", preinstall)

    def test_download_filter_matches_cia_and_rejects_non_cia_assets(self):
        version = validator.read_port_version(VERSION_PATH)
        pattern = re.compile(self.manifest["download_filter"])
        for cia_name in (
            f"gtasa-3ds-v{version}.cia",
            "gtasa-3ds-v0.1.0.cia",
            "gtasa-3ds-v0.2.0-alpha.1.cia",
            "gtasa-3ds-v1.0.0.cia",
        ):
            self.assertIsNotNone(pattern.search(cia_name), f"filter should match {cia_name}")

        for rejected in (
            f"gtasa-3ds-v{version}.3dsx",
            "gtasa-3ds-v0.1.0.3dsx",
            f"gtasa-3ds-v{version}-cia-qr.png",
            f"texcache-convert-v{version}-windows-x64.zip",
            f"texcache-convert-v{version}-macos-arm64.tar.gz",
            f"texcache-convert-v{version}-linux-x64.tar.gz",
            "SHA256SUMS",
            f"gtasa-3ds-v{version}.cia.sha256",
        ):
            self.assertIsNone(pattern.search(rejected), f"filter must reject {rejected}")

    def test_screenshots_match_curated_docs_paths(self):
        expected = [
            "01-las-venturas-sunset-flight.png",
            "02-vinewood-sign-dodo.png",
            "03-grove-street.png",
            "04-police-chase-action.png",
            "05-menu-display-hud.png",
            "06-menu-graphics.png",
        ]
        prefix = "https://raw.githubusercontent.com/haritos90/gta-sa-3ds/main/docs/screenshots/"
        screenshots = self.manifest["screenshots"]
        self.assertEqual(len(screenshots), len(expected))
        for item, filename in zip(screenshots, expected):
            self.assertEqual(item["url"], prefix + filename)
            self.assertTrue(isinstance(item["description"], str) and item["description"].strip())

    def test_validator_rejects_wrong_unique_id(self):
        for bad_ids in ([12345], [True], ["1018458"], []):
            mutated = copy.deepcopy(self.manifest)
            mutated["unique_ids"] = bad_ids
            path = self._write_temp_manifest(mutated)
            code, _, err = run_validator("--manifest", path)
            self.assertEqual(code, 1)
            self.assertIn("unique_ids", err)

    def test_validator_rejects_download_filter_matching_3dsx(self):
        mutated = copy.deepcopy(self.manifest)
        mutated["download_filter"] = "gtasa-3ds-.*"
        path = self._write_temp_manifest(mutated)
        code, _, err = run_validator("--manifest", path)
        self.assertEqual(code, 1)
        self.assertIn("must not match", err)

    def test_validator_rejects_3dsx_reference_in_text(self):
        mutated = copy.deepcopy(self.manifest)
        mutated["description"] = "Includes .3dsx support."
        path = self._write_temp_manifest(mutated)
        code, _, err = run_validator("--manifest", path)
        self.assertEqual(code, 1)
        self.assertIn(".3dsx", err)

    def test_validator_rejects_missing_icon_and_bad_screenshots(self):
        mutated = copy.deepcopy(self.manifest)
        mutated["icon"] = "https://raw.githubusercontent.com/haritos90/gta-sa-3ds/main/port/3ds/packaging/missing.png"
        mutated["screenshots"] = [mutated["screenshots"][0], mutated["screenshots"][0]]
        path = self._write_temp_manifest(mutated)
        code, _, err = run_validator("--manifest", path)
        self.assertEqual(code, 1)
        self.assertIn("missing repository file", err)
        self.assertIn("Duplicate screenshot URL", err)

    def test_check_screenshots_flag_verifies_local_files(self):
        fake_root = self.tmp_dir / "repo"
        (fake_root / "port" / "3ds" / "packaging").mkdir(parents=True)
        (fake_root / "port" / "3ds" / "packaging" / "icon.png").write_bytes(b"png")
        (fake_root / "port" / "3ds" / "packaging" / "banner.png").write_bytes(b"png")

        errors_missing = validator.validate_manifest(
            self.manifest, repo_root=fake_root, check_screenshots=True
        )
        self.assertEqual(len(errors_missing), len(validator.EXPECTED_SCREENSHOTS))

        shots_dir = fake_root / "docs" / "screenshots"
        shots_dir.mkdir(parents=True)
        for filename in validator.EXPECTED_SCREENSHOTS:
            (shots_dir / filename).write_bytes(b"png")
        errors_present = validator.validate_manifest(
            self.manifest, repo_root=fake_root, check_screenshots=True
        )
        self.assertEqual(errors_present, [])

    def test_release_workflow_ships_cia_only_and_numbered_docs(self):
        workflow_text = RELEASE_WORKFLOW_PATH.read_text(encoding="utf-8")
        self.assertNotIn("3dsx", workflow_text.lower())
        self.assertNotIn(".unistore", workflow_text.lower())
        self.assertIn("gtasa-3ds-${VERSION}.cia", workflow_text)
        self.assertIn("gtasa-3ds-${VERSION}-cia-qr.png", workflow_text)
        self.assertNotIn("texcache-convert-${VERSION}-", workflow_text)
        self.assertIn("https://github.com/haritos90/gta-sa-3ds-texcache-convert/releases", workflow_text)
        self.assertIn("SHA256SUMS", workflow_text)
        self.assertIn("https://github.com/haritos90/gta-sa-multiplatform-downgrader", workflow_text)
        self.assertGreaterEqual(
            workflow_text.count("**TAKES APPROXIMATELY 8.4–14 HOURS ON HARDWARE**"), 2
        )
        qr_index = workflow_text.index("## Install via FBI QR Code")
        spoiler_index = workflow_text.index("<summary><strong>Quick How-To Guides &amp; Install Instructions</strong></summary>")
        self.assertLess(qr_index, spoiler_index)
        self.assertEqual(workflow_text.count("</details>"), 2)

        for guide in (
            "01-downgrade-pc-1.0.md",
            "02-texcache-convert.md",
            "03-game-data.md",
            "04-install-cia.md",
            "05-save-transfer.md",
        ):
            self.assertIn(guide, workflow_text)
        for legacy in (
            "/downgrade-pc-1.0.md",
            "/texcache-convert.md",
            "/game-data.md",
            "/install-cia.md",
            "/save-transfer.md",
        ):
            self.assertNotIn(legacy, workflow_text)

    def test_release_notes_script_executes_both_branches_cleanly(self):
        workflow_text = RELEASE_WORKFLOW_PATH.read_text(encoding="utf-8")
        match = re.search(r"python3 - <<'PY'\n(.*?)\n\s+PY\n", workflow_text, re.DOTALL)
        self.assertIsNotNone(match, "Could not locate inline release notes Python script")
        script_src = textwrap.dedent(match.group(1))

        # Run both initial-release and subsequent-release paths against temporary git repos.
        def run_notes_in_repo(repo_dir, version, sha, previous):
            (repo_dir / "dist").mkdir(exist_ok=True)
            (repo_dir / "dist" / "SHA256SUMS").write_text(
                "0" * 64 + f"  gtasa-3ds-{version}.cia\n", encoding="utf-8"
            )
            runner_temp = repo_dir / "runner-temp"
            runner_temp.mkdir(exist_ok=True)
            env = os.environ.copy()
            env.update(
                {
                    "VERSION": version,
                    "DRAFT": "true",
                    "REPO": "haritos90/gta-sa-3ds",
                    "GITHUB_SHA": sha,
                    "PREVIOUS": previous,
                    "RUNNER_TEMP": str(runner_temp),
                }
            )
            result = subprocess.run(
                [sys.executable, "-"],
                input=script_src,
                cwd=repo_dir,
                env=env,
                capture_output=True,
                text=True,
            )
            self.assertEqual(result.returncode, 0, msg=f"stderr:\n{result.stderr}")
            return (runner_temp / "notes.md").read_text(encoding="utf-8")

        def git_in(repo_dir, *args):
            return subprocess.run(
                ["git", *args],
                cwd=repo_dir,
                check=True,
                capture_output=True,
                text=True,
                env={
                    **os.environ,
                    "GIT_AUTHOR_NAME": "Test",
                    "GIT_AUTHOR_EMAIL": "test@example.com",
                    "GIT_COMMITTER_NAME": "Test",
                    "GIT_COMMITTER_EMAIL": "test@example.com",
                },
            ).stdout.strip()

        repo_dir = self.tmp_dir / "release-repo"
        repo_dir.mkdir()
        git_in(repo_dir, "init")
        (repo_dir / "README.md").write_text("init\n", encoding="utf-8")
        git_in(repo_dir, "add", "README.md")
        git_in(repo_dir, "commit", "-m", "feat(3ds): initial port release baseline commit")
        first_sha = git_in(repo_dir, "rev-parse", "HEAD")

        first_notes = run_notes_in_repo(repo_dir, "v0.1.0", first_sha, "")
        git_in(repo_dir, "tag", "v0.1.0")
        (repo_dir / "README.md").write_text("update\n", encoding="utf-8")
        git_in(repo_dir, "add", "README.md")
        git_in(repo_dir, "commit", "-m", "fix(3ds): verify subsequent release notes generation branch")
        second_sha = git_in(repo_dir, "rev-parse", "HEAD")

        second_notes = run_notes_in_repo(repo_dir, "v0.1.1", second_sha, "v0.1.0")
        self.assertIn("Changes since `v0.1.0`.", second_notes)

        for notes, version in ((first_notes, "v0.1.0"), (second_notes, "v0.1.1")):
            self.assertNotIn("3dsx", notes.lower())
            self.assertIn("01-downgrade-pc-1.0.md", notes)
            self.assertIn("02-texcache-convert.md", notes)
            self.assertIn("03-game-data.md", notes)
            self.assertIn("04-install-cia.md", notes)
            self.assertIn("05-save-transfer.md", notes)
            self.assertIn("**TAKES APPROXIMATELY 8.4–14 HOURS ON HARDWARE**", notes)
            self.assertIn("https://github.com/haritos90/gta-sa-multiplatform-downgrader", notes)
            self.assertIn("https://github.com/haritos90/gta-sa-3ds-texcache-convert/releases", notes)
            self.assertIn(f"gtasa-3ds-{version}.cia", notes)
            self.assertIn(f"gtasa-3ds-{version}-cia-qr.png", notes)
            self.assertNotIn(f"texcache-convert-{version}-", notes)


if __name__ == "__main__":
    unittest.main()
