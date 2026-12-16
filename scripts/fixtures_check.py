#!/usr/bin/env python3
"""Checks the fixtures vendored from lapis-core against lapis-core itself.

The files under shared/lapis-rpc-cpp/tests/fixtures/ (except SOURCE.txt) are byte copies of
lapis-core's protocol/v1/fixtures/ at the pinned tag; CRLF and LF are treated alike. Also
reported: a lapis-core fixture in a watched folder that is not vendored (ipc/ names starting
user-identity- or stats-updated-, and every sidecar/prepare/ file), and a SOURCE.txt tag that
differs from LAPIS_CORE_REF in .github/workflows/verify.yml. --update also vendors such missing
watched fixtures. Standard library only; never changes lapis-core.

Usage: python scripts/fixtures_check.py [--core DIR] [--ref REF] [--require] [--update]
       python scripts/fixtures_check.py --self-test

--core DIR  the lapis-core checkout (else $LAPIS_CORE_DIR, else ../lapis-core beside the repo)
--ref REF   read lapis-core's files at REF with `git show` instead of its working tree
--require   fail when there is no lapis-core, instead of skipping
--update    write the vendored files from lapis-core first, then check
"""
import os
import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VENDORED = "shared/lapis-rpc-cpp/tests/fixtures"
CORE_FIXTURES = "protocol/v1/fixtures"
SOURCE = "SOURCE.txt"
WORKFLOW = ".github/workflows/verify.yml"
# (folder under protocol/v1/fixtures/, name prefixes that must be vendored)
WATCHED = (("ipc", ("user-identity-", "stats-updated-")), ("sidecar/prepare", ("",)))

_SOURCE_TAG = re.compile(r"^lapis-core (\S+)")
_PIN = re.compile(r"(?m)^\s*LAPIS_CORE_REF:\s*(\S+)\s*$")


def normalized(data):
    return data.replace(b"\r\n", b"\n")


def vendored_files(vendored_dir):
    """Relative POSIX paths of every vendored file but SOURCE.txt."""
    vendored_dir = Path(vendored_dir)
    return sorted(p.relative_to(vendored_dir).as_posix() for p in vendored_dir.rglob("*")
                  if p.is_file() and p.name != SOURCE)


class Core:
    """lapis-core's fixtures, from its working tree or, with a ref, from git."""

    def __init__(self, path, ref=None):
        self.path = Path(path)
        self.ref = ref

    def describe(self):
        return f"{self.path} @ {self.ref}" if self.ref else f"{self.path} (working tree)"

    def read(self, rel):
        """The bytes of protocol/v1/fixtures/<rel>, or None when it does not exist."""
        if self.ref is None:
            path = self.path / CORE_FIXTURES / rel
            return path.read_bytes() if path.is_file() else None
        result = subprocess.run(
            ["git", "-C", str(self.path), "show", f"{self.ref}:{CORE_FIXTURES}/{rel}"],
            capture_output=True, check=False)
        return result.stdout if result.returncode == 0 else None

    def names(self, folder):
        """JSON file names directly under protocol/v1/fixtures/<folder>/."""
        if self.ref is None:
            directory = self.path / CORE_FIXTURES / folder
            return sorted(p.name for p in directory.glob("*.json")) if directory.is_dir() else []
        result = subprocess.run(
            ["git", "-C", str(self.path), "ls-tree", "--name-only",
             f"{self.ref}:{CORE_FIXTURES}/{folder}"],
            capture_output=True, text=True, check=False)
        if result.returncode != 0:
            return []
        return sorted(n for n in result.stdout.split() if n.endswith(".json"))


def missing_watched(vendored_dir, core):
    """Relative paths of watched lapis-core fixtures that are not vendored."""
    files = set(vendored_files(vendored_dir))
    missing = []
    for folder, prefixes in WATCHED:
        for name in core.names(folder):
            rel = f"{folder}/{name}"
            if name.startswith(prefixes) and rel not in files:
                missing.append(rel)
    return missing


def source_tag(vendored_dir):
    path = Path(vendored_dir) / SOURCE
    if not path.is_file():
        return None
    first = path.read_text(encoding="utf-8").splitlines()[:1]
    match = _SOURCE_TAG.match(first[0]) if first else None
    return match.group(1) if match else None


def pinned_ref(workflow):
    path = Path(workflow)
    if not path.is_file():
        return None
    match = _PIN.search(path.read_text(encoding="utf-8"))
    return match.group(1) if match else None


def check(vendored_dir, core, workflow):
    """Returns (number of files compared, problems)."""
    problems = []
    files = vendored_files(vendored_dir)
    if not files:
        problems.append(f"no vendored fixtures in {vendored_dir}")
    for rel in files:
        theirs = core.read(rel)
        if theirs is None:
            problems.append(f"{rel}: not in lapis-core ({core.describe()})")
        elif normalized((Path(vendored_dir) / rel).read_bytes()) != normalized(theirs):
            problems.append(f"{rel}: differs from lapis-core ({core.describe()})")
    for rel in missing_watched(vendored_dir, core):
        problems.append(f"{rel}: in lapis-core but not vendored")
    tag = source_tag(vendored_dir)
    pin = pinned_ref(workflow)
    if tag is None:
        problems.append(f"{SOURCE} does not start with 'lapis-core <tag>'")
    elif tag != pin:
        problems.append(f"{SOURCE} names lapis-core {tag} but {WORKFLOW} pins {pin}")
    return len(files), problems


def update(vendored_dir, core):
    """Writes every vendored file, and every missing watched one, from lapis-core.

    Returns problems."""
    problems = []
    for rel in vendored_files(vendored_dir) + missing_watched(vendored_dir, core):
        theirs = core.read(rel)
        if theirs is None:
            problems.append(f"{rel}: not in lapis-core ({core.describe()})")
        else:
            target = Path(vendored_dir) / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(theirs)
    return problems


def core_dir(argv_core, root):
    if argv_core:
        return Path(argv_core)
    if os.environ.get("LAPIS_CORE_DIR"):
        return Path(os.environ["LAPIS_CORE_DIR"])
    return Path(root).parent / "lapis-core"


def run(argv, root=ROOT):
    args = {"--core": None, "--ref": None}
    flags = set()
    position = 0
    while position < len(argv):
        arg = argv[position]
        if arg in args and position + 1 < len(argv):
            args[arg] = argv[position + 1]
            position += 2
            continue
        if arg in ("--require", "--update"):
            flags.add(arg)
            position += 1
            continue
        print(f"fixtures-check: unknown argument {arg}")
        return 2
    root = Path(root)
    location = core_dir(args["--core"], root)
    if not location.is_dir():
        if "--require" in flags:
            print(f"fixtures-check: no lapis-core at {location}")
            return 1
        print(f"fixtures-check: skipped (no lapis-core at {location})")
        return 0
    core = Core(location, args["--ref"])
    vendored_dir = root / VENDORED
    problems = update(vendored_dir, core) if "--update" in flags else []
    count, found = check(vendored_dir, core, root / WORKFLOW)
    problems += found
    if problems:
        for problem in problems:
            print(problem)
        print(f"fixtures-check: {len(problems)} problem(s)")
        return 1
    print(f"fixtures-check: OK ({count} files, {core.describe()})")
    return 0


def self_test():
    import unittest
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import test_fixtures_check
    suite = unittest.defaultTestLoader.loadTestsFromModule(test_fixtures_check)
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    return 0 if result.wasSuccessful() else 1


if __name__ == "__main__":
    if "--self-test" in sys.argv[1:]:
        sys.exit(self_test())
    sys.exit(run(sys.argv[1:]))
