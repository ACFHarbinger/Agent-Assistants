"""Lock the web clipper token field and the pinned clip path."""

from __future__ import annotations

import json
import shutil
import subprocess
import unittest
from html.parser import HTMLParser
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
CLIPPER = ROOT / "extensions" / "web-clipper"
PINNED_PATH = "/ca/clipper/clip"


class _Inputs(HTMLParser):
    def __init__(self) -> None:
        super().__init__()
        self.by_id: dict[str, dict[str, str | None]] = {}

    def handle_starttag(self, tag: str, attrs: list[tuple[str, str | None]]) -> None:
        if tag != "input":
            return
        mapped = dict(attrs)
        ident = mapped.get("id")
        if ident:
            self.by_id[ident] = mapped


def _read(name: str) -> str:
    return (CLIPPER / name).read_text(encoding="utf-8")


_OPTIONS_HARNESS = r"""
const fs = require("fs");
const vm = require("vm");
const source = fs.readFileSync(process.argv[1], "utf8");
const storedSets = [];
const nodes = {};
function node(id) {
  if (!nodes[id]) {
    nodes[id] = {
      id,
      value: "",
      textContent: "",
      listeners: {},
      addEventListener(type, fn) { this.listeners[type] = fn; },
    };
  }
  return nodes[id];
}
const context = {
  console,
  document: {
    querySelector(sel) { return node(sel.replace(/^#/, "")); },
  },
  chrome: {
    storage: {
      local: {
        get: async () => ({ port: 8878, token: "secret-token", path: "/evil" }),
        set: async (value) => { storedSets.push(value); },
      },
    },
  },
};
vm.createContext(context);
vm.runInContext(source, context);
(async () => {
  await new Promise((resolve) => setImmediate(resolve));
  if (nodes.path.value !== "/ca/clipper/clip") {
    throw new Error("options load kept a stored path: " + nodes.path.value);
  }
  nodes.path.value = "/also-evil";
  nodes.port.value = "8878";
  nodes.token.value = "secret-token";
  await nodes.save.listeners.click();
  if (storedSets.length !== 1) {
    throw new Error("save did not write storage");
  }
  if (storedSets[0].path !== "/ca/clipper/clip") {
    throw new Error("save kept an edited path: " + storedSets[0].path);
  }
  process.stdout.write(JSON.stringify({ loaded: nodes.path.value, saved: storedSets[0] }));
})().catch((error) => {
  console.error(error);
  process.exit(1);
});
"""

_POPUP_HARNESS = r"""
const fs = require("fs");
const vm = require("vm");
const source = fs.readFileSync(process.argv[1], "utf8");
const fetches = [];
const nodes = {};
function node(id) {
  if (!nodes[id]) {
    nodes[id] = {
      id,
      value: "",
      textContent: "",
      disabled: false,
      listeners: {},
      addEventListener(type, fn) { this.listeners[type] = fn; },
      replaceChildren() {},
      append() {},
    };
  }
  return nodes[id];
}
const context = {
  console,
  document: {
    querySelector(sel) { return node(sel.replace(/^#/, "")); },
    createElement() { return { textContent: "" }; },
  },
  chrome: {
    storage: {
      local: {
        get: async () => ({ port: 9, token: "secret-token", path: "/evil" }),
      },
    },
    tabs: {
      query: async () => [{ id: 1, url: "https://example.com/article" }],
    },
    scripting: {
      executeScript: async () => [{
        result: {
          html: "<article><p>Readable article body for the clipper listener.</p></article>",
          title: "Example",
          url: "https://example.com/article",
        },
      }],
    },
  },
  fetch: async (url, init) => {
    fetches.push({ url, authorization: init && init.headers && init.headers.Authorization });
    return { ok: true, json: async () => ({ markdown: "ok", warnings: [] }) };
  },
};
vm.createContext(context);
vm.runInContext(source, context);
(async () => {
  for (let i = 0; i < 20 && fetches.length === 0; i += 1) {
    await new Promise((resolve) => setImmediate(resolve));
  }
  if (fetches.length !== 1) {
    throw new Error("popup did not post a clip: " + JSON.stringify(fetches));
  }
  process.stdout.write(JSON.stringify(fetches[0]));
})().catch((error) => {
  console.error(error);
  process.exit(1);
});
"""


class ClipperExtensionTest(unittest.TestCase):
    def test_token_field_is_hidden_and_path_is_pinned(self) -> None:
        parser = _Inputs()
        parser.feed(_read("options.html"))
        token = parser.by_id["token"]
        path = parser.by_id["path"]
        self.assertEqual(token.get("type"), "password")
        self.assertEqual(token.get("autocomplete"), "off")
        self.assertEqual(path.get("value"), PINNED_PATH)
        self.assertIn("readonly", path)

    def test_options_and_popup_always_use_the_clip_path(self) -> None:
        options = _read("options.js")
        popup = _read("popup.js")
        self.assertIn(f'const DEFAULT_PATH = "{PINNED_PATH}"', options)
        self.assertIn(f'const DEFAULT_PATH = "{PINNED_PATH}"', popup)
        self.assertIn("path: DEFAULT_PATH", options)
        self.assertIn("path: DEFAULT_PATH", popup)
        self.assertNotIn("stored.path", options)
        self.assertNotIn("stored.path", popup)
        self.assertNotIn("pathInput.value || DEFAULT_PATH", options)
        self.assertIn(f"http://127.0.0.1:${{port}}${{DEFAULT_PATH}}", popup)

    def test_stored_or_edited_path_cannot_move_the_bearer_token(self) -> None:
        node = shutil.which("node")
        if node is None:
            self.skipTest("node is not on PATH")
        options = subprocess.run(
            [node, "-e", _OPTIONS_HARNESS, str(CLIPPER / "options.js")],
            check=False,
            capture_output=True,
            text=True,
        )
        self.assertEqual(options.returncode, 0, options.stderr)
        saved = json.loads(options.stdout)
        self.assertEqual(saved["loaded"], PINNED_PATH)
        self.assertEqual(saved["saved"]["path"], PINNED_PATH)

        popup = subprocess.run(
            [node, "-e", _POPUP_HARNESS, str(CLIPPER / "popup.js")],
            check=False,
            capture_output=True,
            text=True,
        )
        self.assertEqual(popup.returncode, 0, popup.stderr)
        posted = json.loads(popup.stdout)
        self.assertEqual(posted["url"], f"http://127.0.0.1:9{PINNED_PATH}")
        self.assertEqual(posted["authorization"], "Bearer secret-token")


if __name__ == "__main__":
    unittest.main()
