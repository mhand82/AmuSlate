import "./device-pages.css";
import { pageSession } from "./page-session.mjs";

const form = document.querySelector("[data-provision-form]");
const panel = document.querySelector("[data-setup-key-panel]");
const keyField = document.querySelector("[data-setup-key]");
const expiryText = document.querySelector("[data-expiry]");
const showKey = document.querySelector("[data-show-key]");
let sequence = 0;
let timer;
let issuing = false;

function clearKey() {
  clearTimeout(timer);
  timer = undefined;
  panel.hidden = true;
  keyField.type = "password";
  keyField.value = "";
  expiryText.textContent = "";
  showKey.textContent = "Show key";
}

const { client, setStatus } = pageSession("amuslate-provision-session", () => {
  sequence++;
  issuing = false;
  form.reset();
  form.querySelector("button").disabled = false;
  clearKey();
});

form.addEventListener("submit", async (event) => {
  event.preventDefault();
  if (!client || issuing) return;
  issuing = true;
  const original = sequence;
  const button = event.submitter ?? form.querySelector("button");
  button.disabled = true;
  clearKey();
  setStatus("Issuing setup key…");
  try {
    const result = await client.provisionDevice({
      hardwareUid: form.elements.hardware.value.trim(),
      friendlyName: form.elements.name.value.trim(),
    });
    if (original !== sequence) return;
    if (result.status === "accepted") {
      const expiry = new Date(result.data.expires_at);
      keyField.value = result.data.setup_key;
      expiryText.textContent = `Expires ${new Intl.DateTimeFormat(undefined, {
        dateStyle: "medium", timeStyle: "short",
      }).format(expiry)}`;
      panel.hidden = false;
      timer = setTimeout(clearKey, Math.max(0, Math.min(86400000, expiry.valueOf() - Date.now())));
      setStatus("Setup key issued.");
    } else if (result.status === "access-denied") {
      setStatus("Your account does not have the device provisioning permission.", "error");
    } else if (result.status === "rejected" && result.code === "55000") {
      setStatus("This console is already paired. The owner must remove it first.", "error");
    } else if (result.status === "invalid-request" || result.status === "rejected") {
      setStatus("Check the device ID and inventory name.", "error");
    } else if (result.status === "sign-in") {
      setStatus("Sign in again to issue a setup key.", "error");
    } else {
      setStatus("The key could not be retrieved. Issuing another key invalidates the previous one.", "error");
    }
  } catch {
    if (original === sequence) setStatus("Provisioning is unavailable. Try again.", "error");
  } finally {
    if (original === sequence) {
      issuing = false;
      button.disabled = false;
    }
  }
});

showKey.addEventListener("click", () => {
  const visible = keyField.type === "text";
  keyField.type = visible ? "password" : "text";
  showKey.textContent = visible ? "Show key" : "Hide key";
});
document.querySelector("[data-copy-key]").addEventListener("click", async () => {
  if (!keyField.value) return;
  const original = sequence;
  try {
    await navigator.clipboard.writeText(keyField.value);
    if (original === sequence) setStatus("Setup key copied.");
  } catch {
    if (original === sequence) setStatus("Clipboard unavailable. Show the key to select it.");
  }
});
document.querySelector("[data-dismiss-key]").addEventListener("click", clearKey);
window.addEventListener("pagehide", clearKey);
