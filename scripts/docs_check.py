#!/usr/bin/env python3
"""Checks that docs/reference/ documents every public surface of lapis-emu, and nothing that is gone.

An entry is a level-3 heading `### <kind> `<name>`` followed by the bullet labels of the doc
standard (see docs/reference/README.md). Most kinds are enumerated from the code (`error` is
every `emulator.*` string literal in lapis-emu-steam/prepare/src); `file` and `contract` are
doc-only. Standard library only.

Usage: python scripts/docs_check.py [--self-test]
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
DOCS_DIR = "docs/reference"

LABELS = ("Since", "Params", "Result", "Errors", "Events", "Example", "Notes")
CHECKED_KINDS = ("bridge", "client", "type", "method", "notification", "env", "recipe", "manifest",
                 "error")
DOC_ONLY_KINDS = ("file", "contract")

BRIDGE_HEADER = "lapis-emu-steam/lapis_bridge/lapis_bridge.h"
CLIENT_HEADER = "shared/lapis-rpc-cpp/include/lapis/rpc/client.hpp"
TYPES_HEADER = "shared/lapis-rpc-cpp/include/lapis/rpc/types.hpp"
RPC_SRC = "shared/lapis-rpc-cpp/src"
BRIDGE_DIR = "lapis-emu-steam/lapis_bridge"
PACKAGING_DIR = "packaging"
MANIFEST_DIR = "lapis-emu-steam/packaging"
PREPARE_SRC = "lapis-emu-steam/prepare/src"
JUSTFILE = "justfile"

_COMMENT_OR_LITERAL = re.compile(
    r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|//[^\n]*|/\*.*?\*/', re.DOTALL)
_DECL = r"^\s*(?:[\w:<>]+[\s*&]+)+(\w+)\s*\("
_HEADING = re.compile(r"^###\s+([a-z]+)\s+`([^`]+)`\s*$")
_ANY_HEADING = re.compile(r"^#{2,3}\s")
_LABEL = re.compile(r"^\s*-\s+\*\*(\w+):\*\*")
_LINK = re.compile(r"\]\(\s*(?:\./)?([^)\s#/]+\.md)(?:#[^)]*)?\s*\)")


def strip_cpp_comments(text):
    """Blanks // and /* */ comments, keeping string literals and line numbers."""
    def blank(match):
        token = match.group(0)
        if token.startswith("/"):
            return "\n" * token.count("\n") if token.startswith("/*") else ""
        return token
    return _COMMENT_OR_LITERAL.sub(blank, text)


def bridge_functions(text):
    names = set()
    for line in strip_cpp_comments(text).splitlines():
        if line.lstrip().startswith("#") or "namespace" in line:
            continue
        match = re.match(_DECL, line)
        if match:
            names.add(match.group(1))
    return names


def client_members(text):
    text = strip_cpp_comments(text)
    start = text.find("class Client {")
    if start < 0:
        return set()
    public = text.find("public:", start)
    private = text.find("private:", public)
    if public < 0 or private < 0:
        return set()
    body = text[public + len("public:"):private]
    names = set(re.findall(_DECL, body, re.MULTILINE))
    return {n for n in names if n != "Client" and not n.startswith("operator")}


def types(text):
    pattern = r"(?m)^(?:struct|class|enum\s+class)\s+(\w+)\s*\{"
    return set(re.findall(pattern, strip_cpp_comments(text)))


def sent_methods(text):
    return set(re.findall(r'\bencode\(\s*\w+\s*,\s*"(\w+)"', strip_cpp_comments(text)))


def notifications(text):
    return set(re.findall(r'\bmethod\s*==\s*"(\w+)"', strip_cpp_comments(text)))


def env_vars_cpp(text):
    return set(re.findall(r'L?"(LAPIS_[A-Z0-9_]+)"', strip_cpp_comments(text)))


def env_vars_scripts(text):
    return set(re.findall(r"(?:\$env:|\$\{?)(LAPIS_[A-Z0-9_]+)", text))


def error_codes(text):
    return set(re.findall(r'"(emulator\.[a-z0-9._-]+)"', strip_cpp_comments(text)))


def recipes(text):
    pattern = (r"(?m)^(?!set\b|export\b|alias\b|import\b|mod\b)"
               r"([A-Za-z_][\w-]*)(?:[ \t]+[^:=\n]*)?:(?!=)")
    return set(re.findall(pattern, text))


def parse_docs(name, text):
    """Returns [(kind, entry name, line, set of labels present)] for one doc."""
    del name  # kept for symmetry with the other parsers and for callers' messages
    entries = []
    current = None
    fenced = False
    for number, line in enumerate(text.splitlines(), start=1):
        if line.lstrip().startswith("```"):
            fenced = not fenced
            continue
        if fenced:
            continue
        heading = _HEADING.match(line)
        if heading:
            current = (heading.group(1), heading.group(2), number, set())
            entries.append(current)
            continue
        if _ANY_HEADING.match(line):
            current = None
            continue
        label = _LABEL.match(line)
        if label and current is not None:
            current[3].add(label.group(1))
    return entries


def links(text):
    return set(_LINK.findall(text))


def check(code, docs):
    """code: {kind: {name: source}}; docs: {file name: text}. Returns a list of problems."""
    problems = []
    documented = {}
    for doc in sorted(docs):
        path = f"{DOCS_DIR}/{doc}"
        for kind, name, line, labels in parse_docs(doc, docs[doc]):
            where = f"{path}:{line}"
            if kind not in CHECKED_KINDS and kind not in DOC_ONLY_KINDS:
                problems.append(f"unknown kind '{kind}' at {where}")
                continue
            if (kind, name) in documented:
                problems.append(f"duplicate entry {kind} `{name}` ({where})")
                continue
            documented[(kind, name)] = where
            for label in LABELS:
                if label not in labels:
                    problems.append(f"entry {kind} `{name}` ({where}) lacks **{label}:**")
            if kind in CHECKED_KINDS and name not in code.get(kind, {}):
                problems.append(f"{kind} `{name}` is documented in {where} but not found in code")
    for kind in CHECKED_KINDS:
        for name, source in sorted(code.get(kind, {}).items()):
            if (kind, name) not in documented:
                problems.append(f"{kind} `{name}` is in code ({source}) but not documented")
    linked = links(docs.get("README.md", ""))
    for doc in sorted(docs):
        if doc != "README.md" and doc not in linked:
            problems.append(f"{DOCS_DIR}/{doc} is not linked from {DOCS_DIR}/README.md")
    return problems


def _read(path):
    return path.read_text(encoding="utf-8", errors="replace")


def enumerate_code(root):
    """Returns ({kind: {name: source}}, problems) for the real files under root."""
    root = Path(root)
    code = {kind: {} for kind in CHECKED_KINDS}
    problems = []

    def add(kind, names, source):
        for name in names:
            code[kind].setdefault(name, source)

    def need(rel):
        path = root / rel
        if not path.is_file():
            problems.append(f"expected source file {rel} is missing")
            return None
        return _read(path)

    for kind, rel, parse in (("bridge", BRIDGE_HEADER, bridge_functions),
                             ("client", CLIENT_HEADER, client_members),
                             ("type", TYPES_HEADER, types)):
        text = need(rel)
        if text is not None:
            add(kind, parse(text), rel)

    rpc_sources = sorted((root / RPC_SRC).glob("*.cpp"))
    if not rpc_sources:
        problems.append(f"expected source files {RPC_SRC}/*.cpp are missing")
    for path in rpc_sources:
        rel = path.relative_to(root).as_posix()
        text = _read(path)
        add("method", sent_methods(text), rel)
        add("notification", notifications(text), rel)

    for directory in (BRIDGE_DIR, RPC_SRC):
        for path in sorted((root / directory).glob("*")):
            if path.suffix in (".cpp", ".hpp", ".h") and path.is_file():
                add("env", env_vars_cpp(_read(path)), path.relative_to(root).as_posix())
    scripts = sorted(p for p in (root / PACKAGING_DIR).glob("*") if p.suffix in (".ps1", ".sh"))
    if not scripts:
        problems.append(f"expected packaging scripts {PACKAGING_DIR}/*.ps1, *.sh are missing")
    for path in scripts:
        add("env", env_vars_scripts(_read(path)), path.relative_to(root).as_posix())

    text = need(JUSTFILE)
    if text is not None:
        add("recipe", recipes(text), JUSTFILE)

    add("manifest", (p.name for p in sorted((root / MANIFEST_DIR).glob("*.json"))), MANIFEST_DIR)

    prepare_sources = sorted(p for p in (root / PREPARE_SRC).glob("*")
                             if p.suffix in (".cpp", ".hpp") and p.is_file())
    if not prepare_sources:
        problems.append(f"expected source files {PREPARE_SRC}/*.cpp, *.hpp are missing")
    for path in prepare_sources:
        add("error", error_codes(_read(path)), path.relative_to(root).as_posix())

    for kind in CHECKED_KINDS:
        if not code[kind]:
            problems.append(f"no {kind} found in code: a source file moved or a pattern is stale")
    return code, problems


def read_docs(root):
    directory = Path(root) / DOCS_DIR
    return {p.name: _read(p) for p in sorted(directory.glob("*.md"))}


def self_test():
    import unittest
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import test_docs_check
    suite = unittest.defaultTestLoader.loadTestsFromModule(test_docs_check)
    result = unittest.TextTestRunner(verbosity=1).run(suite)
    return 0 if result.wasSuccessful() else 1


def main(argv):
    if "--self-test" in argv:
        return self_test()
    code, problems = enumerate_code(ROOT)
    docs = read_docs(ROOT)
    if not docs:
        problems.append(f"no {DOCS_DIR}/*.md found")
    problems += check(code, docs)
    if problems:
        for problem in sorted(problems):
            print(problem)
        print(f"docs-check: {len(problems)} problem(s)")
        return 1
    count = sum(len(parse_docs(n, t)) for n, t in docs.items())
    print(f"docs-check: OK ({count} entries)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
