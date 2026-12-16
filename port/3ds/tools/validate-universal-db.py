#!/usr/bin/env python3
"""Validate the Universal-DB application manifest for the New Nintendo 3DS port."""

import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[3]
DEFAULT_MANIFEST = ROOT / "port" / "3ds" / "unistore" / "universal-db.json"
DEFAULT_VERSION_FILE = ROOT / "port" / "3ds" / "VERSION"
DEFAULT_CMAKE_FILE = ROOT / "port" / "3ds" / "CMakeLists.txt"

EXPECTED_REPO = "haritos90/gta-sa-3ds"
EXPECTED_UNIQUE_ID = 0xF8A5A
EXPECTED_SCREENSHOTS = (
    "01-las-venturas-sunset-flight.png",
    "02-vinewood-sign-dodo.png",
    "03-grove-street.png",
    "04-motorcycle-jump.png",
    "05-police-chase-action.png",
    "06-menu-display-hud.png",
    "07-menu-graphics.png",
)
VALID_SYSTEMS = frozenset({"3DS", "DS", "DSi"})
REQUIRED_STRING_FIELDS = (
    "title",
    "author",
    "description",
    "github",
    "download_filter",
    "license",
    "icon",
    "image",
    "source",
    "wiki",
    "preinstall_message",
)
SEMVER_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:-[0-9A-Za-z.-]+)?$")
CMAKE_UNIQUE_ID_RE = re.compile(r"set\(\s*GTASA_CIA_UNIQUE_ID\s+(0x[0-9A-Fa-f]+|[0-9]+)\s*\)")


def read_port_version(version_file):
    """Read and validate the SemVer string from port/3ds/VERSION."""
    text = Path(version_file).read_text(encoding="utf-8").strip()
    if not SEMVER_RE.match(text):
        raise ValueError(f"Invalid SemVer in {version_file}: {text!r}")
    return text


def read_cmake_unique_id(cmake_file):
    """Extract GTASA_CIA_UNIQUE_ID from port/3ds/CMakeLists.txt as an integer."""
    text = Path(cmake_file).read_text(encoding="utf-8")
    match = CMAKE_UNIQUE_ID_RE.search(text)
    if not match:
        raise ValueError(f"GTASA_CIA_UNIQUE_ID not found in {cmake_file}")
    return int(match.group(1), 0)


def _is_nonempty_str(value):
    return isinstance(value, str) and bool(value.strip())


def _is_int_not_bool(value):
    return isinstance(value, int) and not isinstance(value, bool)


def validate_manifest(
    manifest_data,
    *,
    repo_root=ROOT,
    expected_unique_id=EXPECTED_UNIQUE_ID,
    port_version="0.1.0",
    check_screenshots=False,
):
    """Validate a parsed Universal-DB manifest dictionary and return error messages."""
    errors = []
    if not isinstance(manifest_data, dict):
        return ["Manifest root must be a JSON object"]

    for field in REQUIRED_STRING_FIELDS:
        if field not in manifest_data or not _is_nonempty_str(manifest_data[field]):
            errors.append(f"Field '{field}' must be a non-empty string")

    github = manifest_data.get("github")
    if _is_nonempty_str(github) and github != EXPECTED_REPO:
        errors.append(f"Field 'github' must be {EXPECTED_REPO!r}, got {github!r}")

    raw_prefix = f"https://raw.githubusercontent.com/{EXPECTED_REPO}/main/"
    repo_url = f"https://github.com/{EXPECTED_REPO}"

    systems = manifest_data.get("systems")
    if not isinstance(systems, list) or not systems or not all(_is_nonempty_str(s) for s in systems):
        errors.append("Field 'systems' must be a non-empty list of strings")
    else:
        invalid_systems = [s for s in systems if s not in VALID_SYSTEMS]
        if invalid_systems:
            errors.append(f"Field 'systems' contains unsupported values: {invalid_systems}")
        if "3DS" not in systems:
            errors.append("Field 'systems' must include '3DS'")

    categories = manifest_data.get("categories")
    if not isinstance(categories, list) or not categories or not all(_is_nonempty_str(c) for c in categories):
        errors.append("Field 'categories' must be a non-empty list of strings")
    elif "game" not in categories:
        errors.append("Field 'categories' must include 'game'")

    unique_ids = manifest_data.get("unique_ids")
    if not isinstance(unique_ids, list) or not unique_ids or not all(_is_int_not_bool(u) for u in unique_ids):
        errors.append("Field 'unique_ids' must be a non-empty list of integers")
    elif unique_ids != [expected_unique_id]:
        errors.append(
            f"Field 'unique_ids' must be [{expected_unique_id}] (0x{expected_unique_id:X}), got {unique_ids!r}"
        )

    prerelease = manifest_data.get("prerelease")
    if not isinstance(prerelease, bool):
        errors.append("Field 'prerelease' must be a boolean")

    license_id = manifest_data.get("license")
    if _is_nonempty_str(license_id) and license_id != "gpl-3.0":
        errors.append(f"Field 'license' must be 'gpl-3.0', got {license_id!r}")

    # Verify download_filter matches only CIA release packages and excludes all other assets.
    download_filter = manifest_data.get("download_filter")
    if _is_nonempty_str(download_filter):
        try:
            pattern = re.compile(download_filter)
        except re.error as exc:
            errors.append(f"Field 'download_filter' is not a valid regex: {exc}")
        else:
            must_match = (
                f"gtasa-3ds-v{port_version}.cia",
                "gtasa-3ds-v0.1.0.cia",
                "gtasa-3ds-v1.0.0-alpha.1.cia",
            )
            must_reject = (
                f"gtasa-3ds-v{port_version}.3dsx",
                "gtasa-3ds-v0.1.0.3dsx",
                f"gtasa-3ds-v{port_version}-cia-qr.png",
                f"texcache-convert-v{port_version}-windows-x64.zip",
                f"texcache-convert-v{port_version}-macos-arm64.tar.gz",
                f"texcache-convert-v{port_version}-linux-x64.tar.gz",
                "SHA256SUMS",
                f"gtasa-3ds-v{port_version}.cia.sha256",
            )
            for asset in must_match:
                if not pattern.search(asset):
                    errors.append(f"download_filter {download_filter!r} failed to match {asset!r}")
            for asset in must_reject:
                if pattern.search(asset):
                    errors.append(f"download_filter {download_filter!r} must not match {asset!r}")

    for asset_field in ("icon", "image"):
        url = manifest_data.get(asset_field)
        if not _is_nonempty_str(url):
            continue
        if not url.startswith(raw_prefix) or not url.endswith(".png"):
            errors.append(f"Field '{asset_field}' must be a raw GitHub PNG URL under {raw_prefix}")
            continue
        rel_path = url[len(raw_prefix):]
        local_path = Path(repo_root) / rel_path
        if not local_path.is_file():
            errors.append(f"Field '{asset_field}' references missing repository file: {rel_path}")

    source_url = manifest_data.get("source")
    if _is_nonempty_str(source_url) and source_url != repo_url:
        errors.append(f"Field 'source' must be {repo_url!r}, got {source_url!r}")

    wiki_url = manifest_data.get("wiki")
    if _is_nonempty_str(wiki_url) and not wiki_url.startswith(repo_url):
        errors.append(f"Field 'wiki' must point under {repo_url}")

    preinstall = manifest_data.get("preinstall_message")
    if _is_nonempty_str(preinstall):
        lower = preinstall.lower()
        if "new nintendo 3ds" not in lower and "new 3ds" not in lower:
            errors.append("Field 'preinstall_message' must state the New Nintendo 3DS requirement")
        if "sdmc:/3ds/gtasa/" not in preinstall:
            errors.append("Field 'preinstall_message' must reference sdmc:/3ds/gtasa/")
        if "texcache-convert" not in preinstall:
            errors.append("Field 'preinstall_message' must mention texcache-convert")
        if "8.4" not in preinstall or "14" not in preinstall:
            errors.append("Field 'preinstall_message' must mention the 8.4-14 hour on-console conversion time")

    screenshots = manifest_data.get("screenshots")
    if not isinstance(screenshots, list) or not screenshots:
        errors.append("Field 'screenshots' must be a non-empty list")
    else:
        seen_urls = set()
        seen_names = []
        screenshot_prefix = f"{raw_prefix}docs/screenshots/"
        for idx, item in enumerate(screenshots):
            if not isinstance(item, dict):
                errors.append(f"screenshots[{idx}] must be an object with 'url' and 'description'")
                continue
            url = item.get("url")
            desc = item.get("description")
            if not _is_nonempty_str(url):
                errors.append(f"screenshots[{idx}].url must be a non-empty string")
                continue
            if not _is_nonempty_str(desc):
                errors.append(f"screenshots[{idx}].description must be a non-empty string")
            if not url.startswith(screenshot_prefix) or not url.endswith(".png"):
                errors.append(f"screenshots[{idx}].url must be under {screenshot_prefix} and end with .png")
                continue
            if url in seen_urls:
                errors.append(f"Duplicate screenshot URL: {url}")
            seen_urls.add(url)
            name = url[len(screenshot_prefix):]
            seen_names.append(name)
            if check_screenshots:
                local_shot = Path(repo_root) / "docs" / "screenshots" / name
                if not local_shot.is_file():
                    errors.append(f"Screenshot file does not exist locally: docs/screenshots/{name}")
        if tuple(seen_names) != EXPECTED_SCREENSHOTS:
            errors.append(
                f"Field 'screenshots' filenames must match curated order {list(EXPECTED_SCREENSHOTS)}, "
                f"got {seen_names}"
            )

    serialized = json.dumps(manifest_data)
    if ".3dsx" in serialized.lower():
        errors.append("Manifest must not reference .3dsx packages")

    return errors


def validate_manifest_file(
    manifest_path,
    *,
    repo_root=ROOT,
    version_file=DEFAULT_VERSION_FILE,
    cmake_file=DEFAULT_CMAKE_FILE,
    check_screenshots=False,
):
    """Load and validate a Universal-DB JSON file against repository metadata."""
    path = Path(manifest_path)
    if not path.is_file():
        return [f"Manifest file not found: {path}"]
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        return [f"Invalid JSON in {path}: {exc}"]
    try:
        port_version = read_port_version(version_file)
        expected_unique_id = read_cmake_unique_id(cmake_file)
    except (OSError, ValueError) as exc:
        return [str(exc)]
    return validate_manifest(
        data,
        repo_root=repo_root,
        expected_unique_id=expected_unique_id,
        port_version=port_version,
        check_screenshots=check_screenshots,
    )


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        description="Validate the Universal-DB source/apps manifest for gta-sa-3ds."
    )
    parser.add_argument(
        "--manifest",
        type=Path,
        default=DEFAULT_MANIFEST,
        help=f"Path to Universal-DB manifest JSON (default: {DEFAULT_MANIFEST})",
    )
    parser.add_argument(
        "--version-file",
        type=Path,
        default=DEFAULT_VERSION_FILE,
        help=f"Path to port VERSION file (default: {DEFAULT_VERSION_FILE})",
    )
    parser.add_argument(
        "--cmake-file",
        type=Path,
        default=DEFAULT_CMAKE_FILE,
        help=f"Path to port CMakeLists.txt (default: {DEFAULT_CMAKE_FILE})",
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Validate the manifest and exit non-zero on errors (default behavior).",
    )
    parser.add_argument(
        "--check-screenshots",
        action="store_true",
        help="Require all referenced docs/screenshots/*.png files to exist locally.",
    )
    return parser.parse_args(argv)


def main(argv=None):
    args = parse_args(argv)
    errors = validate_manifest_file(
        args.manifest,
        repo_root=ROOT,
        version_file=args.version_file,
        cmake_file=args.cmake_file,
        check_screenshots=args.check_screenshots,
    )
    if errors:
        for error in errors:
            print(f"ERROR: {error}", file=sys.stderr)
        return 1
    print(f"OK: {args.manifest} passed Universal-DB manifest validation")
    return 0


if __name__ == "__main__":
    sys.exit(main())
