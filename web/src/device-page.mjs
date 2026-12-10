import "./device-pages.css";
import { pageSession } from "./page-session.mjs";

const form = document.querySelector("[data-pair-form]");
const update = document.querySelector("[data-refresh]");
const more = document.querySelector("[data-load-more]");
const list = document.querySelector("[data-devices]");
const empty = document.querySelector("[data-device-empty]");
const dialog = document.querySelector("[data-revoke-dialog]");
const message = document.querySelector("[data-revoke-message]");
const PAGE_SIZE = 20;
const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
let sequence = 0;
let active = false;
let busy = false;
let selected;
let nextDevice;

const { client, setStatus } = pageSession("amuslate-owner-session", (account) => {
  sequence++;
  active = !!account;
  selected = undefined;
  if (dialog.open) dialog.close();
  form.reset();
  list.replaceChildren();
  nextDevice = null;
  empty.hidden = true;
  more.hidden = true;
  setBusy(false);
  if (active) void perform((current) => readDevices(false, current));
});

function setBusy(value) {
  busy = value;
  for (const control of form.elements) control.disabled = value;
  update.disabled = value;
  more.disabled = value;
  for (const button of list.querySelectorAll("button")) button.disabled = value;
}

function dateLabel(timestamp) {
  if (!timestamp) return "";
  const date = new Date(timestamp);
  return Number.isFinite(date.valueOf())
    ? new Intl.DateTimeFormat(undefined, { dateStyle: "medium", timeStyle: "short" }).format(date)
    : "";
}

function deviceRow(device) {
  const name = device.friendly_name || "Amuslate console";
  const row = document.createElement("li");
  row.className = "device-row";
  const text = document.createElement("div");
  const title = document.createElement("h3");
  title.textContent = name;
  const details = document.createElement("p");
  const lastSeen = dateLabel(device.last_seen_at);
  details.textContent = [device.hardware_uid, lastSeen && `Last seen ${lastSeen}`].filter(Boolean).join(" · ");
  text.append(title, details);
  const remove = document.createElement("button");
  remove.className = "subtle";
  remove.textContent = "Remove";
  remove.setAttribute("aria-label", `Remove ${name}`);
  remove.disabled = busy;
  remove.addEventListener("click", () => {
    if (busy || !active || dialog.open) return;
    selected = device;
    message.textContent = `${name} will need a new setup key to pair again.`;
    dialog.returnValue = "";
    dialog.showModal();
  });
  row.append(text, remove);
  return row;
}

async function perform(operation) {
  if (busy || !active || !client) return;
  const original = sequence;
  const current = () => original === sequence;
  setBusy(true);
  setStatus("");
  try {
    await operation(current);
  } catch {
    if (current()) setStatus("The request could not be completed. Try again.", "error");
  } finally {
    if (current()) setBusy(false);
  }
}

async function readDevices(append, current = () => active) {
  const beforeDeviceId = append ? nextDevice : null;
  const result = await client.listMyPairedDevices({ limit: PAGE_SIZE, beforeDeviceId });
  if (!current()) return false;
  if (result.status !== "accepted") {
    if (result.status === "sign-in") {
      form.reset();
      list.replaceChildren();
      empty.hidden = true;
      more.hidden = true;
      nextDevice = null;
      setStatus("Sign in again to view linked consoles.", "error");
    } else {
      setStatus("Could not load your consoles. Refresh to try again.", "error");
    }
    return false;
  }
  if (!append) list.replaceChildren();
  for (const device of result.data) {
    if (UUID.test(device?.device_id)) list.append(deviceRow(device));
  }
  empty.hidden = list.childElementCount !== 0;
  nextDevice = result.data.length === PAGE_SIZE ? result.data.at(-1)?.device_id ?? null : null;
  more.hidden = !UUID.test(nextDevice);
  return true;
}

form.addEventListener("submit", (event) => {
  event.preventDefault();
  void perform(async (current) => {
    const result = await client.confirmDevicePairing({
      hardwareUid: form.elements.hardware.value.trim(),
      displayCode: form.elements.code.value,
      friendlyName: form.elements.name.value.trim() || null,
    });
    if (!current()) return;
    if (result.status === "accepted" && result.data?.state === "paired") {
      form.reset();
      const refreshed = await readDevices(false, current);
      if (current()) setStatus(refreshed ? "Console paired. Tap Check pairing on your console."
        : "Console paired. Tap Check pairing on your console, then refresh this list.");
    } else if (result.status === "invalid-request") {
      setStatus("Enter a device ID and the full 16-character pairing code.", "error");
    } else if (result.status === "access-denied" || result.status === "rejected") {
      setStatus("Pairing was declined. Check the code and that setup is still active.", "error");
    } else if (result.status === "sign-in") {
      form.reset();
      list.replaceChildren();
      empty.hidden = true;
      more.hidden = true;
      nextDevice = null;
      setStatus("Sign in again to pair the console.", "error");
    } else {
      setStatus("Pairing could not be confirmed. Retry with the same code.", "error");
    }
  });
});
update.addEventListener("click", () => void perform((current) => readDevices(false, current)));
more.addEventListener("click", () => {
  if (nextDevice) void perform((current) => readDevices(true, current));
});
dialog.addEventListener("close", () => {
  const device = selected;
  selected = undefined;
  if (!device || dialog.returnValue !== "revoke") return;
  void perform(async (current) => {
    const result = await client.revokeDevicePairing(device.device_id);
    if (!current()) return;
    const refreshed = await readDevices(false, current);
    if (!current()) return;
    if (result.status === "accepted" && result.data === true) {
      setStatus(refreshed ? "Console removed." : "Console removed. Refresh the list to update it.");
    } else if (result.status === "sign-in") {
      setStatus("Sign in again to see your consoles.", "error");
    } else if (result.status !== "accepted") {
      setStatus("Removal could not be confirmed. Check your devices before retrying.", "error");
    }
  });
});
