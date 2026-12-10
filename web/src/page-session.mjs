import { AmuslateOnlineClient } from "./online-client.mjs";
import { createPageAuth } from "./browser-auth.mjs";

export function pageSession(storageKey, accountChanged) {
  const status = document.querySelector("[data-status]");
  const signIn = document.querySelector("[data-sign-in]");
  const signOut = document.querySelector("[data-sign-out]");
  const guest = document.querySelectorAll("[data-guest]");
  const privateSections = document.querySelectorAll("[data-authenticated]");
  const identity = document.querySelector("[data-account-name]");

  function setStatus(text, kind = "") {
    status.textContent = text;
    status.dataset.kind = kind;
  }

  const auth = createPageAuth({
    projectUrl: import.meta.env.VITE_SUPABASE_URL,
    publicKey: import.meta.env.VITE_SUPABASE_PUBLISHABLE_KEY,
    storageKey,
  });
  if (!auth) {
    for (const control of signIn.elements) control.disabled = true;
    setStatus("This build needs a development project URL and publishable key.", "error");
    return { client: null, setStatus };
  }

  const client = new AmuslateOnlineClient({
    projectOrigin: auth.origin, publishableKey: auth.publicKey, getSession: () => auth.currentSession(),
  });
  let activeId;
  auth.watch((account) => {
    if (activeId === account?.id && activeId !== undefined) return;
    activeId = account?.id ?? null;
    for (const element of guest) element.hidden = !!account;
    for (const element of privateSections) element.hidden = !account;
    identity.textContent = account?.email ?? "";
    signIn.reset();
    setStatus("");
    accountChanged(account);
  });

  signIn.addEventListener("submit", async (event) => {
    event.preventDefault();
    const button = event.submitter ?? signIn.querySelector("button");
    if (button.disabled) return;
    const fields = new FormData(signIn);
    button.disabled = true;
    setStatus("Signing in…");
    try {
      if (!await auth.signIn(String(fields.get("email")).trim(), String(fields.get("password")))) {
        setStatus("Sign-in failed. Check your email address and password.", "error");
      }
    } catch {
      setStatus("Sign-in is unavailable. Try again.", "error");
    } finally {
      signIn.elements.password.value = "";
      button.disabled = false;
    }
  });

  signOut.addEventListener("click", async () => {
    signOut.disabled = true;
    // Remove private view data immediately, even if sign-out cannot reach Auth.
    const previousId = activeId;
    accountChanged(null);
    for (const element of privateSections) element.hidden = true;
    try {
      if (!await auth.signOut()) throw new Error("Sign-out unavailable");
    } catch {
      if (activeId === previousId) {
        for (const element of privateSections) element.hidden = false;
        accountChanged({ id: previousId, email: identity.textContent });
        setStatus("Sign-out could not be completed. Try again.", "error");
      }
    } finally {
      signOut.disabled = false;
    }
  });
  return { client, setStatus };
}
