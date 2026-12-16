// Only the private beta shares a sign-in. Never store a password, role or profile.
import { createSessionFetch } from './session-fetch.mjs';

export async function authRequest(config, path, body, token) {
  const headers = { 'Content-Type': 'application/json', apikey: config.key };
  if (token) headers.Authorization = 'Bearer ' + token;
  const res = await fetch(config.origin + '/auth/v1/' + path, {
    method: 'POST', headers, body: JSON.stringify(body), credentials: 'omit',
    redirect: 'error', cache: 'no-store', signal: AbortSignal.timeout(8000),
  });
  if (!res.ok) {
    const error = new Error('Account service declined the request.');
    error.status = res.status;
    throw error;
  }
  return res.status === 204 ? null : res.json();
}

export function browserSession(config, getSession, changed) {
  const key = 'amuslate-login/' + config.origin;
  let database;
  function open() {
    return database ??= new Promise((resolve,reject) => {
      const req = indexedDB.open('amuslate-beta-login',1);
      req.onupgradeneeded = () => req.result.createObjectStore('sessions');
      req.onsuccess = () => resolve(req.result);
      req.onerror = () => reject(req.error);
    });
  }
  // Compare the sign-in ID in the same transaction as each update so late
  // renewals and old tabs cannot overwrite a logout or another account.
  async function record(change) {
    const db = await open();
    return new Promise((resolve,reject) => {
      const tx = db.transaction('sessions',change ? 'readwrite' : 'readonly');
      const store = tx.objectStore('sessions');
      const req = store.get(key);
      let value;
      req.onsuccess = () => {
        value = req.result;
        if (!change) return;
        const next = change(value);
        if (next === undefined) return;
        if (next === null) store.delete(key);
        else store.put(next,key);
        value = next;
      };
      tx.oncomplete = () => resolve(value);
      tx.onabort = () => reject(tx.error);
    });
  }
  const channel = 'BroadcastChannel' in window ? new BroadcastChannel(key) : null;
  function signal() {
    channel?.postMessage('changed');
    try { localStorage.setItem(key,crypto.randomUUID()); } catch {}
  }
  async function reconcile() {
    const original = getSession();
    if (original && !original.loginId) return;
    const saved = await record().catch(() => undefined);
    if (getSession() === original && original?.loginId !== saved?.loginId) changed();
  }
  if (channel) channel.onmessage = reconcile;
  else window.addEventListener('storage',e => { if (e.key === key) void reconcile(); });
  window.addEventListener('pageshow',e => { if (e.persisted) void reconcile(); });
  document.addEventListener('visibilitychange',() => { if (!document.hidden) void reconcile(); });

  async function save(current) {
    if (!current.refreshToken || !navigator.locks) return false;
    const saved = { loginId:crypto.randomUUID(), accountId:current.accountId,
      accessToken:current.accessToken, refreshToken:current.refreshToken, email:current.email };
    await record(() => saved);
    current.loginId = saved.loginId;
    signal();
    return true;
  }
  async function clear(current) {
    if (!current?.loginId) return;
    const result = await record(old => old?.loginId === current.loginId ? null : undefined);
    if (result === null) {
      await fetch('/entry',{method:'POST',headers:{'Content-Type':'application/json'},
        body:JSON.stringify({action:'logout'}),redirect:'error',keepalive:true}).catch(()=>{});
      signal();
    }
  }
  async function renew(refreshToken) {
    const original = getSession();
    const request = () => authRequest(config,'token?grant_type=refresh_token',{refresh_token:refreshToken});
    if (!original?.loginId) return request();
    return navigator.locks.request(key,async () => {
      const saved = await record();
      if (!saved || saved.loginId !== original.loginId || original !== getSession()) return null;
      if (saved.refreshToken !== refreshToken) {
        return { access_token:saved.accessToken, refresh_token:saved.refreshToken, user:{id:saved.accountId} };
      }
      const data = await request();
      if (data?.user?.id !== saved.accountId || !data.access_token || !data.refresh_token) return null;
      const next = await record(old => old?.loginId === saved.loginId
        ? {...old,accessToken:data.access_token,refreshToken:data.refresh_token} : undefined);
      return next?.loginId === saved.loginId ? data : null;
    });
  }
  return { read: () => record(), save, clear, fetch:createSessionFetch({getSession,renew}) };
}
