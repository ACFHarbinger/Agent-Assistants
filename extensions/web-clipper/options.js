const DEFAULT_PATH = "/ca/clipper/clip";
const portInput = document.querySelector("#port");
const pathInput = document.querySelector("#path");
const tokenInput = document.querySelector("#token");
const status = document.querySelector("#status");

chrome.storage.local.get({ port: 8878, token: "" }).then((stored) => {
  portInput.value = String(stored.port || 8878);
  pathInput.value = DEFAULT_PATH;
  tokenInput.value = stored.token || "";
});

document.querySelector("#save").addEventListener("click", async () => {
  const port = Number(portInput.value);
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    status.textContent = "Port must be a number from 1 to 65535.";
    return;
  }
  pathInput.value = DEFAULT_PATH;
  await chrome.storage.local.set({ port, path: DEFAULT_PATH, token: tokenInput.value.trim() });
  status.textContent = "Saved.";
});
