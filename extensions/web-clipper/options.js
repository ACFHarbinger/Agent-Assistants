const DEFAULT_PATH = "/ca/clipper/clip";
const portInput = document.querySelector("#port");
const pathInput = document.querySelector("#path");
const tokenInput = document.querySelector("#token");
const status = document.querySelector("#status");

chrome.storage.local.get({ port: 8878, token: "", path: DEFAULT_PATH }).then((stored) => {
  portInput.value = String(stored.port || 8878);
  pathInput.value = stored.path || DEFAULT_PATH;
  tokenInput.value = stored.token || "";
});

document.querySelector("#save").addEventListener("click", async () => {
  const port = Number(portInput.value);
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    status.textContent = "Port must be a number from 1 to 65535.";
    return;
  }
  let path = String(pathInput.value || DEFAULT_PATH).trim() || DEFAULT_PATH;
  if (!path.startsWith("/")) path = `/${path}`;
  await chrome.storage.local.set({ port, path, token: tokenInput.value.trim() });
  status.textContent = "Saved.";
});
