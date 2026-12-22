#!/usr/bin/env python3
"""Check a release version, its candidate draft and its package before publishing.

usage: release-package.py COMMAND [options]

version    compare the tag with port/3ds/VERSION, or name the candidate's
           version when --tag is empty, and print version=, commit=, draft=
           and previous=, the highest version tag below it
notes      check .github/release-notes.md against the updater panel's limits
           and against the notes of every earlier version tag
candidate  look for the version's draft in a list of releases and print found=
           and release_id=; a new candidate requires that no release exists
verify     check the files of a package: names, SHA256SUMS, embedded version
           and commit

The list of releases holds one JSON object per line with the id, tag_name,
draft, target_commitish and assets fields of the GitHub API.
"""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[3]
VERSION_FILE = Path("port/3ds/VERSION")
NOTES_FILE = Path(".github/release-notes.md")
# The updater panel shows 9 wrapped lines of 276 pixels from a 511-byte text.
NOTES_LINES = 7
NOTES_COLUMNS = 46
NOTES_BYTES = 320
SUMS_NAME = "SHA256SUMS"
SEMVER_RE = re.compile(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(?:-([0-9A-Za-z-]+(?:\.[0-9A-Za-z-]+)*))?")
COMMIT_RE = re.compile(r"[0-9a-f]{40}")
# The build embeds at least this many digits of the commit.
BUILD_ID_DIGITS = 9


class ReleaseError(Exception):
    """A reason not to publish."""


def git(root, *arguments):
    result = subprocess.run(["git", "-C", str(root), *arguments], capture_output=True, check=False)
    if result.returncode:
        raise ReleaseError(f"git {arguments[0]} failed: {result.stderr.decode(errors='replace').strip()}")
    return result.stdout


def file_version(root):
    text = (Path(root) / VERSION_FILE).read_text(encoding="utf-8").strip()
    if not SEMVER_RE.fullmatch(text):
        raise ReleaseError(f"{VERSION_FILE} holds {text!r}, expected MAJOR.MINOR.PATCH with an optional -suffix")
    return "v" + text


def require_file_version(root, version):
    expected = file_version(root)
    if version != expected:
        raise ReleaseError(f"version {version!r} does not match {VERSION_FILE} ({expected!r})")


def package_names(version):
    base = f"gtasa-3ds-{version}"
    return [f"{base}.cia", f"{base}-cia-qr.png", f"{base}.elf", f"{base}.map"]


def release_version(root, tag):
    """Return the version to release; an empty tag asks for a candidate's version."""
    version = file_version(root)
    if tag:
        require_file_version(root, tag)
    elif git(root, "tag", "--list", version).strip():
        raise ReleaseError(f"{version} is already tagged: raise {VERSION_FILE} before building a candidate")
    return version


def version_key(tag):
    # SemVer precedence: a suffix sorts before its release, numeric parts by value
    major, minor, patch, suffix = SEMVER_RE.fullmatch(tag[1:]).groups()
    parts = [(0, int(part), "") if part.isdigit() else (1, 0, part) for part in suffix.split(".")] if suffix else []
    return int(major), int(minor), int(patch), not suffix, parts


def earlier_tags(root, version):
    """Return the version tags below a version, highest first and whatever their ancestry."""
    tags = [tag for tag in git(root, "tag", "--list", "v*").decode().split() if SEMVER_RE.fullmatch(tag[1:])]
    return sorted((tag for tag in tags if version_key(tag) < version_key(version)), key=version_key, reverse=True)


def notes_problems(data):
    """Return every way the release notes break the limits of the updater panel."""
    problems = []
    lines = data.decode("latin-1").removesuffix("\n").split("\n")
    if len(data) > NOTES_BYTES:
        problems.append(f"{len(data)} bytes, at most {NOTES_BYTES} fit")
    if len(lines) > NOTES_LINES:
        problems.append(f"{len(lines)} lines, at most {NOTES_LINES} fit")
    for number, line in enumerate(lines, 1):
        if not re.fullmatch(r"- \S(.*\S)?", line):
            problems.append(f"line {number} is not a '- ' bullet")
        if len(line) > NOTES_COLUMNS:
            problems.append(f"line {number} has {len(line)} characters, at most {NOTES_COLUMNS} fit")
        if not re.fullmatch(r"[ -~]*", line):
            problems.append(f"line {number} is not plain ASCII")
    return problems


def check_notes(root, version):
    data = (Path(root) / NOTES_FILE).read_bytes()
    problems = notes_problems(data)
    if problems:
        raise ReleaseError(f"{NOTES_FILE}: {'; '.join(problems)}")
    # A release cut from a side branch can leave the notes of an older one here.
    for tag in earlier_tags(root, version):
        if git(root, "ls-tree", "--name-only", tag, "--", str(NOTES_FILE)) \
                and git(root, "show", f"{tag}:{NOTES_FILE}") == data:
            raise ReleaseError(f"{NOTES_FILE} still holds the notes of {tag}: rewrite it for {version}")


def read_releases(path):
    lines = Path(path).read_text(encoding="utf-8").splitlines()
    return [json.loads(line) for line in lines if line.strip()]


def find_candidate(releases, version, commit, new):
    """Return the version's draft, or None when no release of that version exists."""
    found = [release for release in releases if release["tag_name"] == version]
    if not found:
        return None
    if new:
        raise ReleaseError(f"a release or draft of {version} exists already: delete the draft to build a new candidate")
    if len(found) > 1:
        raise ReleaseError(f"{len(found)} releases of {version} exist: keep only the tested draft")
    release = found[0]
    if not release["draft"]:
        raise ReleaseError(f"{version} is already published")
    if release["target_commitish"] != commit:
        raise ReleaseError(f"the draft of {version} was built from {release['target_commitish']}, the tag is {commit}")
    names = sorted(asset["name"] for asset in release["assets"])
    expected = sorted(package_names(version) + [SUMS_NAME])
    if names != expected:
        raise ReleaseError(f"the draft of {version} holds {names}, expected {expected}")
    return release


def read_sums(path):
    sums = {}
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r"([0-9a-f]{64}) [ *](\S+)", line)
        if not match or match.group(2) in sums:
            raise ReleaseError(f"{SUMS_NAME} has an unexpected line: {line!r}")
        sums[match.group(2)] = match.group(1)
    return sums


def title_version(version):
    """Return the CIA title version that CMakeLists.txt derives from a version."""
    major, minor, patch = (int(part) for part in SEMVER_RE.fullmatch(version[1:]).groups()[:3])
    return (2 + major * 10 + minor) * 1024 + patch


def read_cia_version(path):
    tool = Path(__file__).resolve().with_name("console-deploy.py")
    spec = importlib.util.spec_from_file_location("gtasa_console_deploy", tool)
    module = importlib.util.module_from_spec(spec)
    # Its dataclasses look their own module up by name while loading.
    sys.modules[spec.name] = module
    spec.loader.exec_module(module)
    try:
        return module.read_local_cia(path)[1]
    except module.DeployError as error:
        raise ReleaseError(f"{Path(path).name}: {error}") from error


def verify_package(directory, version, commit):
    directory = Path(directory)
    names = package_names(version)
    present = sorted(path.name for path in directory.iterdir())
    if present != sorted(names + [SUMS_NAME]):
        raise ReleaseError(f"the package holds {present}, expected {sorted(names + [SUMS_NAME])}")
    sums = read_sums(directory / SUMS_NAME)
    if sorted(sums) != sorted(names):
        raise ReleaseError(f"{SUMS_NAME} lists {sorted(sums)}, expected {sorted(names)}")
    for name in names:
        data = (directory / name).read_bytes()
        if not data:
            raise ReleaseError(f"{name} is empty")
        if hashlib.sha256(data).hexdigest() != sums[name]:
            raise ReleaseError(f"{name} does not match {SUMS_NAME}")
    embedded = read_cia_version(directory / names[0])
    if embedded != title_version(version):
        raise ReleaseError(f"{names[0]} carries title version {embedded}, {version} needs {title_version(version)}")
    # The CIA compresses its code, so the version strings are read from the ELF.
    code = (directory / names[2]).read_bytes()
    if version[1:].encode() + b"\0" not in code:
        raise ReleaseError(f"{names[2]} does not embed version {version[1:]}")
    # A build with uncommitted changes ends its commit in "+" and fails here.
    if not any(commit[:digits].encode() + b"\0" in code for digits in range(BUILD_ID_DIGITS, len(commit) + 1)):
        raise ReleaseError(f"{names[2]} was not built from commit {commit}")


def commit_text(text):
    if not COMMIT_RE.fullmatch(text):
        raise argparse.ArgumentTypeError(f"{text!r} is not a full commit hash")
    return text


def parse_args(arguments):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root", type=Path, default=ROOT, help="checkout of the release commit")
    commands = parser.add_subparsers(dest="command", required=True)
    command = commands.add_parser("version")
    command.add_argument("--tag", default="", help="pushed tag; empty for a release candidate")
    command = commands.add_parser("notes")
    command.add_argument("--version", required=True)
    command = commands.add_parser("candidate")
    command.add_argument("--releases", type=Path, required=True, help="list of releases, one JSON object per line")
    command.add_argument("--version", required=True)
    command.add_argument("--commit", type=commit_text, required=True)
    command.add_argument("--new", action="store_true", help="fail when a release of the version exists")
    command.add_argument("--assets", type=Path, help="write the draft's asset ids and names to this file")
    command = commands.add_parser("verify")
    command.add_argument("--dir", type=Path, required=True)
    command.add_argument("--version", required=True)
    command.add_argument("--commit", type=commit_text, required=True)
    return parser.parse_args(arguments)


def run(options):
    if options.command == "version":
        version = release_version(options.root, options.tag)
        commit = git(options.root, "rev-parse", "HEAD").decode().strip()
        previous = next(iter(earlier_tags(options.root, version)), "")
        print(f"version={version}\ncommit={commit}\ndraft={'false' if options.tag else 'true'}\nprevious={previous}")
        return
    require_file_version(options.root, options.version)
    if options.command == "notes":
        check_notes(options.root, options.version)
        print(f"OK: {NOTES_FILE}")
    elif options.command == "candidate":
        release = find_candidate(read_releases(options.releases), options.version, options.commit, options.new)
        if release and options.assets:
            rows = [f"{asset['id']} {asset['name']}\n" for asset in release["assets"]]
            options.assets.write_text("".join(rows), encoding="utf-8")
        print(f"found={'true' if release else 'false'}\nrelease_id={release['id'] if release else ''}")
    else:
        verify_package(options.dir, options.version, options.commit)
        print(f"OK: {options.version} from {options.commit}")


def main(arguments=None):
    options = parse_args(arguments)
    try:
        run(options)
    except (ReleaseError, OSError) as error:
        print(f"::error::{error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
