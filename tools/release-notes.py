#!/usr/bin/env python3
"""Writes a release's notes (Markdown) from git's history and GitHub's pull requests: release.yml's changelog.

usage: release-notes.py [VERSION] [--to REF] [--from REF | --since DATE] [--repo OWNER/NAME]
                        [--no-gh] [-o FILE]

What changed between the previous release's tag and --to (default HEAD), one line per pull request (main's history is
squash merges, each subject its pull request's title ending in "(#N)"), grouped:

- **Fixes**: the fixes of PC's own bugs (every build has them; until 2026-12-07 they were under GTA_FIXES): a title
  that starts with "Fix" or names GTA_FIXES or SilentPatch, or a change that adds a GTA_FIXES switch or a fix's
  comment ("Fix from SilentPatch", "a fix of PC's own") to src/ or port/. Those from SilentPatch say so.
- **Port changes**: the Linux, macOS and Windows ports and the renderers: a change to port/ or nix/linux-port-shell.nix,
  or a title that names a port (Linux, macOS, Metal, Vulkan, OpenGL, x64...).
- **Build and tools**: tools/, .github/, nix/, devenv, and ide/ when nothing of src/ changed with it.
- **Decompilation**: everything else (src/, docs/ and their notes, and the merges of the matching decompilation,
  Almamu/gtasa-windows-matching, this repository's upstream), summed up as a count.

- **Script fixes**: the fixes in the shipped `data/script/main.scm` and `script.img` (README, "The scripts"): every
  commit of the `scm/sources` submodule (Almamu/sa_scm_sources) after `scm/base-commit`, each linked, when the
  submodule is checked out (CI: `git submodule update --init scm/sources`); all of them, as every release ships them.
- **Data fixes**: the fixes in the shipped text data files (README, "The data files"): every commit of the
  `datafiles/sources` submodule (Almamu/sa_data_files) after `datafiles/base-commit` (its tag `pc-1.0`), each linked,
  when the submodule is checked out, but `datafiles/text-base-commit`'s (tags `pc-1.0-text` and `pc-1.0-text-eu`, the texts' sources, bases);
  all of them, as every release ships them.

The previous release is the newest tag `v*` reachable from --to's parent (so --to may be the new tag itself). With no
earlier tag (the first release), the notes cover what came since the Linux port began, #4428 (2026-11-30): the ports'
whole history, which is what a first release of them has to show; --from (a ref) or --since (a date) choose another
start. The notes say which.

gh (GitHub's CLI) gives the repository's URL and checks each pull request's number and title (`gh pr list`, one call
for the range); --no-gh uses git's data alone, the URL from the `origin` remote. It needs the history from the
previous tag on (CI: actions/checkout with fetch-depth 0).
"""
import argparse
import collections
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# the first release's start: the Linux port's first pull request
FIRST_START_PR = 4428
PR_SUFFIX = re.compile(r"\s*\(#(\d+)\)$")
# an agent's prefix, "#5007 (spH): ", "#4421 (x64): " or "#4956: ": the tracking issue and the agent's name
PREFIX = re.compile(r"^(?:#\d+(?:,\s*#\d+)*\s*)?(?:\([^)]*\)\s*)?:\s+")
FIX_TITLE = re.compile(r"^(?:#\d+(?:,\s*#\d+)*\s*)?(?:\([^)]*\)\s*)?:?\s*Fix(es)?\b|GTA_FIXES|SilentPatch")
# what a fix adds to src/ or port/: the old switch, or the comments a fix has at its code
FIX_LINE = re.compile(r"GTA_FIXES|Fix from SilentPatch|[Aa] fix of PC's own")
PORT_TITLE = re.compile(r"\b(Linux|macOS|Mac|Metal|Vulkan|OpenGL|GL ES|SDL2?|renderers?|x64|x86-64|arm64|aarch64|"
                        r"Windows|port|ports|FFmpeg|OpenAL)\b")
BUILD_PATHS = (".github/", "nix/", "tools/", "devenv")
PORT_PATHS = ("port/", "nix/linux-port-shell.nix")
# the matching decompilation's own upkeep (before the split, and in upstream's merges): counted with it
DECOMPILATION_TITLE = re.compile(r"precompiled header|\.pch\b|\bcopies\b|count window|FAKEMATCH|\.bss\b|"
                                 r"^Merge .*gtasa-windows-matching")
# the scripts' sources (submodule) and their base, for the script fixes
SCM_SOURCES = os.path.join(ROOT, "scm", "sources")
SCM_BASE = os.path.join(ROOT, "scm", "base-commit")
SCM_FIX_PREFIX = re.compile(r"^Fix:\s*")
# the text data files (submodule) and their base, for the data fixes
DATA_SOURCES = os.path.join(ROOT, "datafiles", "sources")
DATA_BASE = os.path.join(ROOT, "datafiles", "base-commit")
DATA_TEXT_BASE = os.path.join(ROOT, "datafiles", "text-base-commit")  # the texts' sources: a base, not a fix
# a GitHub release's body is at most 125,000 characters
MAX_BODY = 120000


def git(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=True).stdout


def previous_tag(to):
    """The newest tag v* reachable from to's parent, or None."""
    result = subprocess.run(["git", "describe", "--tags", "--abbrev=0", "--match", "v*", f"{to}^"], cwd=ROOT,
                            capture_output=True, text=True)
    return result.stdout.strip() or None


def commit_of_pr(number, to):
    """The commit of main's history whose subject ends in (#number)."""
    for line in git("log", "--first-parent", "--format=%H %s", to).splitlines():
        sha, _, subject = line.partition(" ")
        match = PR_SUFFIX.search(subject)
        if match and int(match.group(1)) == number:
            return sha
    return None


def commits(start, to, since):
    """[(sha, subject, date)] of to's first-parent history after start (or since a date), oldest first."""
    args = ["log", "--first-parent", "--reverse", "--format=%H%x00%s%x00%as"]
    if since:
        args += [f"--since={since}", to]
    else:
        args.append(f"{start}..{to}" if start else to)
    return [tuple(line.split("\0")) for line in git(*args).splitlines() if line]


def changed_files(sha):
    return [path for path in git("diff-tree", "--no-commit-id", "--name-only", "-r", "-m", "--first-parent",
                                 sha).splitlines() if path]


def adds_fix_switch(sha):
    """Whether the commit adds a GTA_FIXES switch or a fix's comment to src/ or port/ (not for a merge)."""
    if len(git("rev-list", "--parents", "-n", "1", sha).split()) > 2:
        return False
    diff = git("show", "--format=", "--unified=0", sha, "--", "src", "port")
    return any(line.startswith("+") and FIX_LINE.search(line) for line in diff.splitlines())


def classify(subject, files, sha):
    if DECOMPILATION_TITLE.search(subject) and subject.startswith("Merge"):
        return "decompilation"
    if FIX_TITLE.search(subject) or adds_fix_switch(sha):
        return "fixes"
    if any(path.startswith(PORT_PATHS) for path in files) or PORT_TITLE.search(subject):
        return "port"
    touches_src = any(path.startswith(("src/", "asm/")) for path in files)
    if DECOMPILATION_TITLE.search(subject):
        return "decompilation"
    if any(path.startswith(BUILD_PATHS) for path in files):
        return "build"
    if not touches_src and any(path.startswith("ide/") for path in files):
        return "build"
    return "decompilation"


def tidy(subject):
    """A subject as a changelog line: without its pull request number, the agent's prefix and a (GTA_FIXES) the
    section already says; 'from SilentPatch' kept, or added where the title only names it."""
    title = PR_SUFFIX.sub("", subject)
    title = PREFIX.sub("", title, count=1)
    title = re.sub(r"\s*\(GTA_FIXES\)", "", title).strip()
    if "SilentPatch" in subject and "from SilentPatch" not in title:
        title += " (from SilentPatch)"
    return title or subject


def repository(use_gh, given):
    if given:
        return f"https://github.com/{given}"
    if use_gh:
        result = subprocess.run(["gh", "repo", "view", "--json", "url", "-q", ".url"], cwd=ROOT, capture_output=True,
                                text=True)
        if result.returncode == 0 and result.stdout.strip():
            return result.stdout.strip()
    url = git("remote", "get-url", "origin").strip()
    match = re.search(r"github\.com[:/](.+?)(?:\.git)?$", url)
    return f"https://github.com/{match.group(1)}" if match else url


def gh_titles(numbers, repo_url, first_date):
    """{number: title} of the merged pull requests among numbers, from gh (one search: merged since the range's first
    commit's date)."""
    if not numbers:
        return {}
    repo = repo_url.split("github.com/", 1)[-1]
    result = subprocess.run(["gh", "pr", "list", "--repo", repo, "--state", "merged", "--limit", "5000", "--search",
                             f"merged:>={first_date}", "--json", "number,title"], cwd=ROOT,
                            capture_output=True, text=True)
    if result.returncode:
        print(f"gh pr list failed ({result.stderr.strip()[:200]}): git's subjects only", file=sys.stderr)
        return {}
    wanted = set(numbers)
    return {pr["number"]: pr["title"] for pr in json.loads(result.stdout) if pr["number"] in wanted}


def script_fixes():
    """[(sha, subject)] of the scm/sources commits after scm/base-commit, oldest first; None if the submodule isn't
    checked out."""
    if not os.path.exists(os.path.join(SCM_SOURCES, ".git")) or not os.path.exists(SCM_BASE):
        return None
    # the commits after the original PC 1.0 source (tag pc_1.00): the base was squash-merged together with the
    # first fix (scm/base-commit is the base's own commit, tagged v1.0-base, off master), so master's first commit
    # after pc_1.00 is the base and SYND4's fix, then one squashed commit per fix
    result = subprocess.run(["git", "-C", SCM_SOURCES, "log", "--reverse", "--format=%H%x00%s", "0cd6863b8c4f4f431da5187298c7e547bd300673..HEAD"],
                            capture_output=True, text=True)
    if result.returncode:
        return None
    return [tuple(line.split("\0")) for line in result.stdout.splitlines() if line]


def data_fixes():
    """[(sha, subject)] of the datafiles/sources commits after datafiles/base-commit, oldest first; None if the
    submodule isn't checked out."""
    if not os.path.exists(os.path.join(DATA_SOURCES, ".git")) or not os.path.exists(DATA_BASE):
        return None
    base = next((line.strip() for line in open(DATA_BASE, encoding="utf-8")
                 if line.strip() and not line.startswith("#")), None)
    result = subprocess.run(["git", "-C", DATA_SOURCES, "log", "--reverse", "--format=%H%x00%s", f"{base}..HEAD"],
                            capture_output=True, text=True)
    if not base or result.returncode:
        return None
    text_bases = {line.split()[0] for line in open(DATA_TEXT_BASE, encoding="utf-8")
                  if line.strip() and not line.startswith("#")} if os.path.exists(DATA_TEXT_BASE) else set()
    return [tuple(line.split("\0")) for line in result.stdout.splitlines()
            if line and line.split("\0")[0] not in text_bases]


def submodule_repository(path):
    url = subprocess.run(["git", "config", "-f", os.path.join(ROOT, ".gitmodules"), f"submodule.{path}.url"],
                         capture_output=True, text=True).stdout.strip()
    return re.sub(r"\.git$", "", url)


def scm_repository():
    return submodule_repository("scm/sources")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("version", nargs="?", help="the release's version, for the heading (default: --to's name)")
    parser.add_argument("--to", default="HEAD", help="the release's commit or tag (default HEAD)")
    start = parser.add_mutually_exclusive_group()
    start.add_argument("--from", dest="start", help="the previous release's ref (default: the newest v* tag before --to)")
    start.add_argument("--since", help="a date to start from instead of a ref (git log --since)")
    parser.add_argument("--repo", help="OWNER/NAME (default: gh's, else the origin remote's)")
    parser.add_argument("--no-gh", action="store_true", help="git's data only")
    parser.add_argument("-o", "--output", help="write the notes here (default: stdout)")
    args = parser.parse_args()

    to = args.to
    version = args.version or to
    repo_url = repository(not args.no_gh, args.repo)
    start, since, scope = args.start, args.since, None
    if start:
        scope = f"Changes since {start}"
    elif since:
        scope = f"Changes since {since}"
    else:
        start = previous_tag(to)
        if start:
            scope = f"Changes since [{start}]({repo_url}/releases/tag/{start})"
        else:
            first = commit_of_pr(FIRST_START_PR, to)
            if not first:
                sys.exit(f"no previous v* tag, and #{FIRST_START_PR} isn't in {to}'s history: give --from or --since")
            start = f"{first}^"
            date = git("log", "-1", "--format=%as", first).strip()
            scope = (f"The first release: everything since the Linux port began ([#{FIRST_START_PR}]({repo_url}/pull/"
                     f"{FIRST_START_PR}), {date}), the ports' whole history")

    entries = commits(None if since else start, to, since)
    numbers = []
    for sha, subject, _ in entries:
        match = PR_SUFFIX.search(subject)
        if match:
            numbers.append(int(match.group(1)))
    titles = {} if args.no_gh or not entries else gh_titles(numbers, repo_url, entries[0][2])

    groups = collections.defaultdict(list)
    for sha, subject, date in entries:
        match = PR_SUFFIX.search(subject)
        number = int(match.group(1)) if match else None
        if number and number in titles:
            subject = titles[number] + f" (#{number})"
        kind = classify(subject, changed_files(sha), sha)
        link = f"[#{number}]({repo_url}/pull/{number})" if number else f"[{sha[:9]}]({repo_url}/commit/{sha})"
        groups[kind].append(f"- {tidy(subject)} ({link})")

    out = [f"# gtasa-pc {version}", "",
           f"{scope}: {len(entries)} pull requests and commits.", "",
           "Built from this release's commit by `.github/workflows/release.yml`, every build with the fixes of PC's own bugs. No "
           "game files are included but the game's scripts, compiled from source with their fixes (`data/script`), and its text data files with their fixes (`data/`, `models/effects.fxp`, `stream.ini`): install your own copy of *Grand Theft Auto: San Andreas* 1.0 for PC and point the "
           "build at it (the README's [Releases](" + repo_url + "#releases) section says how, and how to use each "
           "build's debug files).", ""]
    sections = [("fixes", "Fixes"), ("port", "Port changes (Linux, macOS, Windows, renderers)"),
                ("build", "Build and tools")]
    for kind, heading in sections:
        if groups[kind]:
            out += [f"## {heading} ({len(groups[kind])})", ""] + groups[kind] + [""]
        if kind == "fixes":
            fixes = script_fixes()
            if fixes is None:
                print("scm/sources isn't checked out: no script fixes listed", file=sys.stderr)
            elif fixes:
                url = scm_repository()
                out += [f"## Script fixes (`data/script`) ({len(fixes)})", "",
                        "The fixed `main.scm` and `script.img` in every archive, compiled from "
                        f"[sa_scm_sources]({url}) (README, [The scripts]({repo_url}#the-scripts-mainscm-and-scriptimg)):",
                        ""]
                out += [f"- {SCM_FIX_PREFIX.sub('', subject)} ([{sha[:9]}]({url}/commit/{sha}))" for sha, subject in fixes]
                out += [""]
            fixes = data_fixes()
            if fixes is None:
                print("datafiles/sources isn't checked out: no data fixes listed", file=sys.stderr)
            elif fixes:
                url = submodule_repository("datafiles/sources")
                out += [f"## Data fixes (`data/`) ({len(fixes)})", "",
                        "The fixed text data files in every archive, from "
                        f"[sa_data_files]({url}) (README, [The data files]({repo_url}#the-data-files)):", ""]
                out += [f"- {PR_SUFFIX.sub('', SCM_FIX_PREFIX.sub('', subject))} ([{sha[:9]}]({url}/commit/{sha}))"
                        for sha, subject in fixes]
                out += [""]
    out += ["## Decompilation", ""]
    count = len(groups["decompilation"])
    line = (f"{count} pull requests and merges of the decompilation and its notes (the matching decompilation is "
            "[gtasa-windows-matching](https://github.com/Almamu/gtasa-windows-matching))")
    out += [line + ". [Progress on decompilati.onl](https://decompilati.onl/projects/"
            "grand-theft-auto-san-andreas-compact-exe).", ""]
    text = "\n".join(out)
    if len(text) > MAX_BODY:
        cut = text.rfind("\n", 0, MAX_BODY - 200)
        text = text[:cut] + f"\n\n(cut short at GitHub's release size: the full list is `git log {start}..{to}`)\n"
    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
