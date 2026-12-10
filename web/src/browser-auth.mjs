import { createClient } from "@supabase/supabase-js";

function isPublicKey(key) {
  if (typeof key !== "string" || key.length > 4096) return false;
  if (/^sb_publishable_[A-Za-z0-9_-]+$/.test(key)) return true;
  const parts = key.split(".");
  if (parts.length !== 3 || !parts.every((part) => /^[A-Za-z0-9_-]+$/.test(part))) return false;
  try {
    return JSON.parse(atob(parts[1].replaceAll("-", "+").replaceAll("_", "/"))).role === "anon";
  } catch {
    return false;
  }
}

export function createPageAuth({ projectUrl, publicKey, storageKey }) {
  if (!isPublicKey(publicKey) || !projectUrl) return null;
  let origin;
  try {
    const url = new URL(projectUrl);
    if (url.protocol !== "https:" || url.pathname !== "/" || url.username || url.password || url.search || url.hash) {
      return null;
    }
    origin = url.origin;
  } catch {
    return null;
  }
  let supabase;
  try {
    supabase = createClient(origin, publicKey, {
      auth: {
        storage: globalThis.sessionStorage, storageKey, persistSession: true,
        autoRefreshToken: true, detectSessionInUrl: false,
      },
    });
  } catch {
    return null;
  }

  return {
    origin,
    publicKey,
    watch(callback) {
      const { data } = supabase.auth.onAuthStateChange((_event, session) => {
        const account = session ? { id: session.user.id, email: session.user.email ?? "" } : null;
        // The SDK callback holds its auth lock. Leave it before reading a session.
        queueMicrotask(() => callback(account));
      });
      return () => data.subscription.unsubscribe();
    },
    async currentSession() {
      const { data, error } = await supabase.auth.getSession();
      return error || !data.session ? null : {
        accountId: data.session.user.id,
        accessToken: data.session.access_token,
      };
    },
    async signIn(email, password) {
      const { error } = await supabase.auth.signInWithPassword({ email, password });
      return !error;
    },
    async signOut() {
      const { error } = await supabase.auth.signOut({ scope: "local" });
      return !error;
    },
  };
}
