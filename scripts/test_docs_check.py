#!/usr/bin/env python3
"""Tests of scripts/docs_check.py. Run directly or with `python scripts/docs_check.py --self-test`."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import docs_check as dc  # noqa: E402

FULL = "\n".join(f"- **{label}:** x" for label in dc.LABELS)


def entry(kind, name, body=FULL):
    return f"### {kind} `{name}`\n\n{body}\n"


class CodeParsers(unittest.TestCase):
    def test_bridge_skips_comments(self):
        text = ("#include <string>\nnamespace lapis_bridge {\n"
                "// void old_hook() noexcept;\n/* void gone(int a);\n */\n"
                "void start(uint32_t appid, const char *name) noexcept;\n"
                "void apply_inbound(const std::function<void(const std::string &)> &f) noexcept;\n}\n")
        self.assertEqual(dc.bridge_functions(text), {"start", "apply_inbound"})

    def test_client_members(self):
        text = ("class Client {\npublic:\n"
                "    explicit Client(Config config = Config::from_environment()) noexcept;\n"
                "    ~Client();\n    Client(const Client&) = delete;\n"
                "    Client& operator=(const Client&) = delete;\n"
                "    bool start() noexcept;\n    std::string game_id() const noexcept;\n"
                "    // bool hidden() noexcept;\n"
                "private:\n    void secret();\n};\n")
        self.assertEqual(dc.client_members(text), {"start", "game_id"})

    def test_types_exclude_nested(self):
        text = ("struct Config {\n};\nstruct Notification {\n    enum class Type { A, B };\n};\n"
                "enum class State {\n    Disabled,\n};\n// struct Old {\n")
        self.assertEqual(dc.types(text), {"Config", "Notification", "State"})

    def test_sent_methods_and_notifications(self):
        text = ('std::string encode(std::uint64_t id, const char* method, Json p) {}\n'
                'return encode(id, "userIdentity", p);\n'
                'return encode(id, "hello", {{"token", t}});\n'
                'if (method == "suspended") {} else if (method == "resumed") {}\n'
                '// if (method == "old") {}\n')
        self.assertEqual(dc.sent_methods(text), {"userIdentity", "hello"})
        self.assertEqual(dc.notifications(text), {"suspended", "resumed"})

    def test_env_vars(self):
        cpp = 'variable(L"LAPIS_X"); variable("LAPIS_Y"); // "LAPIS_GONE"\n'
        self.assertEqual(dc.env_vars_cpp(cpp), {"LAPIS_X", "LAPIS_Y"})
        scripts = ('# Needs LAPIS_COMMENT\nif ($env:LAPIS_Z) {}\nx="${LAPIS_W:-}"\n'
                   'echo "$LAPIS_V"\n')
        self.assertEqual(dc.env_vars_scripts(scripts), {"LAPIS_Z", "LAPIS_W", "LAPIS_V"})

    def test_error_codes(self):
        text = ('return {-32000, "emulator.invalid_app_id", m, false};\n'
                '// "emulator.old_code" is gone\n/* "emulator.older" */\n'
                'const char *a = "emulator"; const char *b = "sidecar.error";\n'
                'x("emulator.write_failed");\n')
        self.assertEqual(dc.error_codes(text), {"emulator.invalid_app_id", "emulator.write_failed"})

    def test_recipes(self):
        text = ('set windows-shell := ["powershell.exe"]\nexport FOO := "1"\n\n'
                "# Run all builds\n[windows]\nverify:\n    @& ./x.ps1\n\n"
                "[unix]\nverify:\n    bash x.sh\n\n[unix]\nstage platform:\n    bash s.sh\n"
                'ship-push message:\n    git commit -m "{{message}}"\n')
        self.assertEqual(dc.recipes(text), {"verify", "stage", "ship-push"})


class Docs(unittest.TestCase):
    def test_parse_ignores_fenced_headings(self):
        text = entry("bridge", "start") + "```\n### bridge `fake`\n```\n"
        entries = dc.parse_docs("a.md", text)
        self.assertEqual([(k, n) for k, n, _, _ in entries], [("bridge", "start")])
        self.assertEqual(entries[0][3], set(dc.LABELS))

    def test_labels_end_at_next_heading(self):
        text = "### bridge `start`\n\n## Other\n\n" + FULL + "\n"
        self.assertEqual(dc.parse_docs("a.md", text)[0][3], set())

    def test_links(self):
        text = "[a](a.md) [b](./b.md#x) [c](../c.md) [d](https://x/d.md)"
        self.assertEqual(dc.links(text), {"a.md", "b.md"})

    def test_check_clean(self):
        code = {"bridge": {"start": "h"}}
        docs = {"README.md": "[x](x.md)", "x.md": entry("bridge", "start") + entry("file", "f.txt")}
        self.assertEqual(dc.check(code, docs), [])

    def test_check_problems(self):
        code = {"bridge": {"start": "h", "stop": "h"}}
        docs = {
            "README.md": "[x](x.md)",
            "x.md": (entry("bridge", "start") + entry("bridge", "start") + entry("bridge", "stopp")
                     + entry("widget", "w") + entry("contract", "prepare", "- **Since:** x")),
            "y.md": "",
        }
        problems = "\n".join(dc.check(code, docs))
        self.assertIn("bridge `stop` is in code (h) but not documented", problems)
        self.assertIn("bridge `stopp` is documented in docs/reference/x.md:", problems)
        self.assertIn("duplicate entry bridge `start`", problems)
        self.assertIn("unknown kind 'widget'", problems)
        self.assertIn("entry contract `prepare` (docs/reference/x.md:", problems)
        self.assertIn("lacks **Notes:**", problems)
        self.assertIn("docs/reference/y.md is not linked from docs/reference/README.md", problems)
        self.assertNotIn("contract `prepare` is documented", problems)


class RealTree(unittest.TestCase):
    def test_enumerate_code(self):
        code, problems = dc.enumerate_code(dc.ROOT)
        self.assertEqual(problems, [])
        for kind in dc.CHECKED_KINDS:
            self.assertTrue(code[kind], kind)
        self.assertIn("start", code["bridge"])
        self.assertIn("apply_inbound", code["bridge"])
        self.assertIn("poll_notification", code["client"])
        self.assertIn("Diagnostics", code["type"])
        self.assertNotIn("Type", code["type"])
        self.assertIn("hello", code["method"])
        self.assertIn("achievementUnlocked", code["notification"])
        self.assertIn("LAPIS_IPC_TOKEN", code["env"])
        self.assertIn("LAPIS_EXTPACK", code["env"])
        self.assertNotIn("LAPIS_SIGNING_KEY", code["env"])
        self.assertIn("docs-check", code["recipe"])
        self.assertIn("lapis-extension.windows.json", code["manifest"])
        self.assertIn("statsUpdated", code["method"])
        self.assertIn("on_stat_changed", code["bridge"])
        self.assertIn("stats_updated", code["client"])
        self.assertIn("Stats", code["type"])
        self.assertIn("StatValue", code["type"])
        self.assertIn("fixtures-check", code["recipe"])
        self.assertNotIn("Kind", code["type"])
        self.assertEqual(set(code["error"]), {
            "emulator.parse_error", "emulator.unknown_method", "emulator.invalid_params",
            "emulator.invalid_app_id", "emulator.unsafe_path", "emulator.write_failed",
            "emulator.result_too_large"})


if __name__ == "__main__":
    unittest.main()
