#!/usr/bin/env python3
"""Checks and stages the game's text data files with their fixes, for the releases.

usage: data-files.py --check
       data-files.py --stage DIR
       data-files.py --fixes

The files are Almamu/sa_data_files (submodule datafiles/sources): every text file of PC 1.0's install (data/**/*.dat,
*.ide, *.ipl, handling.cfg, the zones, the decision makers, models/effects.fxp, stream.ini...) as the base, tagged
pc-1.0, with one commit per fix on top. datafiles/base-commit names the base. The game's texts (text/american.gxt,
french, german, italian and spanish) are there as sources, text/<language>/<TABLE>.txt, which tools/gxt.py compiles; their base is the
commits datafiles/text-base-commit names (tag pc-1.0-text: american and spanish, after the first fixes; tag
pc-1.0-text-eu: french, german and italian, from the European release). Run
`git submodule update --init datafiles/sources` first.

- --check: the base still is PC 1.0's files: at datafiles/base-commit, the sha256 of every file its originals.sha256
  lists has to be the one listed there, and every file of the base but the repository's own (README.md,
  .gitattributes, originals.sha256) has to be listed; the tag pc-1.0, when there, has to be that commit, and the
  checked-out commit has to have it in its history. The texts: at each of datafiles/text-base-commit's bases (its tag,
  when there, has to be it; the checked-out commit has to have it in its history), the languages it added, compiled
  by tools/gxt.py, have to give the sha256s of that commit's text/originals.sha256 (PC 1.0's .gxt files), and the
  checked-out commit's sources have to compile. Cheap: git's objects only, no game file, no checkout of the base.
- --stage DIR: copies the checked-out commit's files (the fixed ones), each at its own path under DIR as it is in
  the game's folder (DIR/data/maps/..., DIR/models/effects.fxp, DIR/stream.ini), and the readme of the release,
  .github/release/data-files.txt, as DIR/data/README-data-files.txt; the texts' sources aren't copied, they're
  compiled into DIR/text/<language>.gxt (each language with base sources). Prints what it copied and the commit.
- --fixes: the fixes, the commits after the base in the checked-out history, oldest first ("<sha> <subject>"), but
  the texts' base, which is no fix.
"""
import argparse
import hashlib
import io
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gxt  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCES = os.path.join(ROOT, "datafiles", "sources")
BASE_COMMIT = os.path.join(ROOT, "datafiles", "base-commit")
README = os.path.join(ROOT, ".github", "release", "data-files.txt")
TEXT_BASE_COMMIT = os.path.join(ROOT, "datafiles", "text-base-commit")
BASE_TAG = "pc-1.0"
TEXT = "text"  # the texts' sources, compiled rather than copied
# the repository's own files, not the game's, and the texts' sources
OWN = {"README.md", ".gitattributes", "originals.sha256", ".gitmodules", ".github", TEXT}


def git(*args, check=True):
    result = subprocess.run(["git", "-C", SOURCES, *args], capture_output=True, check=False)
    if check and result.returncode:
        sys.exit(f"git {' '.join(args)}: {result.stderr.decode(errors='replace').strip()}")
    return result


def pinned_commit(path):
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if line and not line.startswith("#"):
            return line
    sys.exit(f"no commit in {path}")


def base_commit():
    return pinned_commit(BASE_COMMIT)


def text_bases():
    """[(commit, tag, [language])] of datafiles/text-base-commit: each base of the texts, and the languages it added."""
    bases = []
    for line in open(TEXT_BASE_COMMIT, encoding="utf-8"):
        fields = line.split()
        if fields and not fields[0].startswith("#"):
            if len(fields) < 3 or any(language not in gxt.LANGUAGES for language in fields[2:]):
                sys.exit(f"{TEXT_BASE_COMMIT}: '{line.strip()}' isn't '<commit> <tag> <language>...'")
            bases.append((fields[0], fields[1], fields[2:]))
    if not bases:
        sys.exit(f"no commit in {TEXT_BASE_COMMIT}")
    return bases


def check_pinned(commit, tag, what):
    """None, or what's wrong with the pinned commit: there, its tag's, and in the checked-out history."""
    if git("cat-file", "-e", f"{commit}^{{commit}}", check=False).returncode:
        return f"datafiles/sources has no commit {commit} ({what})"
    tagged = git("rev-parse", "-q", "--verify", f"refs/tags/{tag}^{{commit}}", check=False).stdout.decode().strip()
    if tagged and tagged != commit:
        return f"the tag {tag} is {tagged}, not {what}'s {commit}"
    if git("merge-base", "--is-ancestor", commit, "HEAD", check=False).returncode:
        return f"datafiles/sources' commit hasn't {what}'s {commit} in its history"
    return None


def build_texts(rev, out, log=print, languages=gxt.LANGUAGES):
    """tools/gxt.py's build of rev's text/ into out: [path of each .gxt]."""
    archive = git("archive", "--format=tar", rev, TEXT, check=False)
    if archive.returncode:
        sys.exit(f"datafiles/sources has no {TEXT}/ at {rev}")
    with tempfile.TemporaryDirectory() as tmp:
        with tarfile.open(fileobj=io.BytesIO(archive.stdout)) as tar:
            if hasattr(tarfile, "data_filter"):  # Python 3.12+ (and the 3.8-3.11 security releases)
                tar.extractall(tmp, filter="data")
            else:
                tar.extractall(tmp)
        try:
            return gxt.build(os.path.join(tmp, TEXT), out, log, languages)
        except gxt.GxtError as e:
            sys.exit(f"the texts at {rev[:9]}: {e}")


def check_texts():
    """[errors] of the texts' bases (each base's languages, built at its commit, against its text/originals.sha256) and
    of the checked-out commit's sources (they have to compile)."""
    errors = []
    covered = []
    for base, tag, languages in text_bases():
        error = check_pinned(base, tag, "datafiles/text-base-commit")
        if error:
            errors.append(error)
            continue
        listed = {}
        for line in git("show", f"{base}:{TEXT}/originals.sha256").stdout.decode().splitlines():
            if line.strip() and not line.startswith("#"):
                digest, path = line.split(None, 1)
                listed[path.strip().lstrip("*")] = digest
        wanted = {f"{language}.gxt" for language in languages}
        with tempfile.TemporaryDirectory() as out:
            built = {os.path.basename(path): path
                     for path in build_texts(base, out, log=lambda line: None, languages=languages)}
            for name in sorted(wanted - set(built)):
                errors.append(f"{TEXT}/{name}: no base sources at {tag} ({base[:9]})")
            for name in sorted(wanted - set(listed)):
                errors.append(f"{TEXT}/{name}: not in {tag}'s {TEXT}/originals.sha256")
            for name in sorted(wanted & set(built) & set(listed)):
                with open(built[name], "rb") as f:
                    digest = hashlib.sha256(f.read()).hexdigest()
                if digest != listed[name]:
                    errors.append(f"{TEXT}/{name}: {tag} doesn't compile to PC 1.0's (sha256 {digest})")
                else:
                    covered.append(name)
    with tempfile.TemporaryDirectory() as out:
        build_texts("HEAD", out, log=lambda line: None)  # exits on a source that doesn't compile
    if not errors:
        print(f"the texts' bases compile to PC 1.0's {', '.join(sorted(covered))}")
    return errors


def tree_files(rev):
    """The game's files in rev's tree: {path: blob sha}."""
    files = {}
    for line in git("ls-tree", "-r", "-z", rev).stdout.split(b"\0"):
        if not line:
            continue
        meta, path = line.split(b"\t", 1)
        path = path.decode()
        if path.split("/", 1)[0] in OWN:
            continue
        files[path] = meta.split()[2].decode()
    return files


def check_sources():
    if not os.path.exists(os.path.join(SOURCES, ".git")):
        sys.exit("datafiles/sources is empty: git submodule update --init datafiles/sources")


def check():
    check_sources()
    base = base_commit()
    error = check_pinned(base, BASE_TAG, "datafiles/base-commit")
    if error:
        sys.exit(error)

    listed = {}
    for line in git("show", f"{base}:originals.sha256").stdout.decode().splitlines():
        if line.strip() and not line.startswith("#"):
            digest, path = line.split(None, 1)
            listed[path.strip().lstrip("*")] = digest
    files = tree_files(base)
    errors = []
    for path in sorted(set(files) - set(listed)):
        errors.append(f"{path}: in the base, not in originals.sha256")
    for path in sorted(set(listed) - set(files)):
        errors.append(f"{path}: in originals.sha256, not in the base")
    for path in sorted(set(files) & set(listed)):
        data = git("cat-file", "blob", files[path]).stdout
        if hashlib.sha256(data).hexdigest() != listed[path]:
            errors.append(f"{path}: not PC 1.0's (sha256 {hashlib.sha256(data).hexdigest()})")
    if not errors:
        print(f"the base {base[:9]} is PC 1.0's {len(files)} text files")
    errors += check_texts()
    for error in errors:
        print(error)
    if errors:
        print(f"the bases differ from PC 1.0's files: {len(errors)} problems")
        return 1
    print("matches")
    return 0


def fixes():
    """[(sha, subject)] of the commits after the base, oldest first."""
    check_sources()
    out = git("log", "--reverse", "--format=%H%x00%s", f"{base_commit()}..HEAD").stdout.decode()
    text_bases_ = {commit for commit, _, _ in text_bases()}
    return [tuple(line.split("\0", 1)) for line in out.splitlines() if line and line.split("\0", 1)[0] not in text_bases_]


def stage(out):
    check_sources()
    files = tree_files("HEAD")
    for path in sorted(files):
        target = os.path.join(out, *path.split("/"))
        os.makedirs(os.path.dirname(target), exist_ok=True)
        with open(target, "wb") as f:
            f.write(git("cat-file", "blob", files[path]).stdout)
    shutil.copyfile(README, os.path.join(out, "data", "README-data-files.txt"))
    texts = build_texts("HEAD", os.path.join(out, TEXT))
    head = git("rev-parse", "HEAD").stdout.decode().strip()
    print(f"{len(files)} files and {len(texts)} texts of sa_data_files {head} ({len(fixes())} fixes) in {out}")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--check", action="store_true", help="the base still is PC 1.0's files")
    group.add_argument("--stage", metavar="DIR", help="copy the fixed files under DIR, at their game paths")
    group.add_argument("--fixes", action="store_true", help="list the fixes (commits after the base)")
    args = parser.parse_args()
    if args.check:
        return check()
    if args.stage:
        return stage(args.stage)
    for sha, subject in fixes():
        print(sha, subject)
    return 0


if __name__ == "__main__":
    sys.exit(main())
