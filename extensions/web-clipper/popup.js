const MAX_HTML = 1400000;
const DEFAULT_PATH = "/ca/clipper/clip";

const status = document.querySelector("#status");
const warnings = document.querySelector("#warnings");
const preview = document.querySelector("#preview");
const fileButton = document.querySelector("#file");

let draft = null;

function setStatus(text) {
  status.textContent = text;
}

function showWarnings(items) {
  warnings.replaceChildren();
  for (const item of items) {
    const line = document.createElement("li");
    line.textContent = item;
    warnings.append(line);
  }
}

async function config() {
  const stored = await chrome.storage.local.get({ port: 8878, token: "", path: DEFAULT_PATH });
  const path = String(stored.path || DEFAULT_PATH);
  return {
    port: Number(stored.port) || 8878,
    token: String(stored.token || ""),
    path: path.startsWith("/") ? path : `/${path}`,
  };
}

async function page() {
  const [tab] = await chrome.tabs.query({ active: true, currentWindow: true });
  if (!tab || tab.id == null) {
    throw new Error("This page cannot be clipped.");
  }
  const url = tab.url || "";
  if (!url.startsWith("http://") && !url.startsWith("https://")) {
    throw new Error("This page cannot be clipped.");
  }
  const [injected] = await chrome.scripting.executeScript({
    target: { tabId: tab.id },
    func: () => ({
      html: document.documentElement ? document.documentElement.outerHTML : "",
      title: document.title || "",
      url: location.href,
    }),
  });
  const result = injected && injected.result;
  if (!result) {
    throw new Error("This page cannot be clipped.");
  }
  return result;
}

async function postClip(body) {
  const { port, token, path } = await config();
  if (!token) {
    throw new Error("Set the clipper token in the extension options.");
  }
  const response = await fetch(`http://127.0.0.1:${port}${path}`, {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      Authorization: `Bearer ${token}`,
    },
    body: JSON.stringify(body),
  });
  const payload = await response.json().catch(() => ({}));
  if (!response.ok) {
    throw new Error(payload.error || `The clip was refused (${response.status}).`);
  }
  return payload;
}

async function loadPreview() {
  const current = await page();
  let html = current.html || "";
  let truncated = false;
  if (html.length > MAX_HTML) {
    html = html.slice(0, MAX_HTML);
    truncated = true;
  }
  draft = {
    url: current.url,
    title: current.title || "",
    html,
    truncated,
    commit: false,
  };
  const outcome = await postClip(draft);
  draft.title = outcome.title || draft.title;
  showWarnings(outcome.warnings || []);
  preview.value = outcome.markdown || "";
  fileButton.disabled = false;
  setStatus(outcome.warnings && outcome.warnings.length ? "Review the note, then save it." : "Ready to save.");
}

fileButton.addEventListener("click", async () => {
  if (!draft) return;
  fileButton.disabled = true;
  setStatus("Saving…");
  try {
    const outcome = await postClip({ ...draft, commit: true });
    showWarnings(outcome.warnings || []);
    setStatus(outcome.path ? `Saved ${outcome.path}` : "Saved.");
  } catch (error) {
    fileButton.disabled = false;
    setStatus(error instanceof Error ? error.message : String(error));
  }
});

loadPreview().catch((error) => {
  setStatus(error instanceof Error ? error.message : String(error));
});
