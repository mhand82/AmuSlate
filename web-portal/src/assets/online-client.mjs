const MATCH_RPC = Object.freeze({
  start: "start_authoritative_match",
  move: "apply_authoritative_command",
  quit: "quit_authoritative_match",
  cancel: "cancel_authoritative_match",
});

const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}$/;
const TOKEN = /^[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+\.[A-Za-z0-9_-]+$/;
const SAVE_GAME = /^[a-z0-9_-]{1,35}$/;

function validCheckpoint(schemaVersion, state) {
  return state === null ? schemaVersion === null
    : typeof state === "object" && !Array.isArray(state) && Number.isInteger(schemaVersion)
      && schemaVersion >= 1 && schemaVersion <= 65535;
}

function captureCheckpoint(schemaVersion, state) {
  if (!validCheckpoint(schemaVersion, state)) return undefined;
  try {
    const json = JSON.stringify(state);
    const limit=schemaVersion===2 && state?.format==='browser-v1'?262000:16384;
    if (new TextEncoder().encode(json).length > limit) return undefined;
    const payload = JSON.parse(json);
    return validCheckpoint(schemaVersion, payload) ? payload : undefined;
  } catch {
    return undefined;
  }
}

function validCloudScope(accountId, gameId) {
  return typeof accountId === "string" && UUID.test(accountId)
    && typeof gameId === "string" && SAVE_GAME.test(gameId);
}

function validCloudAction(action) {
  return !!action && validCloudScope(action.accountId, action.gameId)
    && typeof action.actionId === "string" && UUID.test(action.actionId)
    && Number.isInteger(action.expectedRevision) && action.expectedRevision >= 0
    && action.expectedRevision < 2147483647 && validCheckpoint(action.schemaVersion, action.state);
}

function validAction(action) {
  return UUID.test(action.accountId) && UUID.test(action.matchId) && UUID.test(action.actionId)
    && Object.hasOwn(MATCH_RPC, action.kind)
    && Number.isInteger(action.expectedVersion) && action.expectedVersion >= 1
    && action.expectedVersion < 2147483647
    && (action.kind === "move"
      ? Number.isInteger(action.column) && action.column >= 0 && action.column <= 6
      : action.column === null);
}

function sessionSubject(accessToken) {
  if (typeof accessToken !== "string" || accessToken.length > 8192 || !TOKEN.test(accessToken)) return null;
  try {
    const base64 = accessToken.split(".")[1].replaceAll("-", "+").replaceAll("_", "/");
    const payload = Uint8Array.from(atob(base64), (c) => c.charCodeAt(0));
    // Supabase verifies the signature. This catches a mismatched local session.
    return JSON.parse(new TextDecoder().decode(payload)).sub;
  } catch {
    return null;
  }
}

// One transaction claims a pending action when two tabs share an account and
// resource. Session credentials stay with the session provider.
class IndexedDbOutbox {
  static open(indexedDB = globalThis.indexedDB) {
    return new Promise((resolve, reject) => {
      const request = indexedDB.open(this.databaseName, 1);
      request.onupgradeneeded = () => {
        request.result.createObjectStore(this.storeName, { keyPath: ["accountId", this.scopeKey] });
      };
      request.onerror = () => reject(request.error);
      request.onsuccess = () => {
        const db = request.result;
        db.onversionchange = () => db.close();
        resolve(new this(db));
      };
    });
  }

  constructor(db) {
    this.db = db;
  }

  close() {
    this.db.close();
  }

  load(accountId, resourceId) {
    return this.#read(accountId, resourceId, "readonly", (current) => current);
  }

  stage(action) {
    return this.#read(action.accountId, action[this.constructor.scopeKey], "readwrite", (current, store) => {
      if (current) return current;
      store.add(action);
      return action;
    });
  }

  discard(accountId, resourceId, actionId) {
    return this.#read(accountId, resourceId, "readwrite", (current, store) => {
      if (current?.actionId !== actionId) return false;
      store.delete([accountId, resourceId]);
      return true;
    });
  }

  #read(accountId, resourceId, mode, handle) {
    return new Promise((resolve, reject) => {
      const storeName = this.constructor.storeName;
      const tx = this.db.transaction(storeName, mode, mode === "readwrite" ? { durability: "strict" } : {});
      const store = tx.objectStore(storeName);
      const request = store.get([accountId, resourceId]);
      let result;
      let failure;
      request.onsuccess = () => {
        try {
          result = handle(request.result, store);
        } catch (error) {
          failure = error;
          tx.abort();
        }
      };
      tx.onabort = () => reject(failure ?? tx.error ?? new Error("Outbox transaction aborted"));
      tx.oncomplete = () => resolve(result);
    });
  }
}

export class IndexedDbMatchOutbox extends IndexedDbOutbox {
  static databaseName = "amuslate-online";
  static storeName = "pending-match-actions";
  static scopeKey = "matchId";
}

export class IndexedDbCheckpointOutbox extends IndexedDbOutbox {
  static databaseName = "amuslate-cloud-checkpoints";
  static storeName = "pending-cloud-checkpoints";
  static scopeKey = "gameId";
}

export class AmuslateOnlineClient {
  constructor({ projectOrigin, publishableKey, getSession, outbox, checkpointOutbox,
    fetch = globalThis.fetch.bind(globalThis),
    makeActionId = () => globalThis.crypto.randomUUID() }) {
    const origin = new URL(projectOrigin);
    if (origin.protocol !== "https:" || origin.username || origin.password || origin.search
      || origin.hash || origin.pathname !== "/" || !publishableKey) {
      throw new TypeError("Configure a trusted HTTPS Supabase origin and a publishable key");
    }
    this.origin = origin.origin;
    this.publishableKey = publishableKey;
    this.getSession = getSession;
    this.outbox = outbox;
    this.checkpointOutbox = checkpointOutbox;
    this.fetch = fetch;
    this.makeActionId = makeActionId;
  }

  async submit({ matchId, kind, expectedVersion, column = null }) {
    const session = await this.#session();
    if (!session) return { status: "sign-in" };
    const action = {
      accountId: session.accountId, matchId, actionId: this.makeActionId(), kind, expectedVersion, column,
    };
    if (!validAction(action)) return { status: "invalid-request" };

    let pending;
    try {
      pending = await this.outbox.stage(action);
    } catch {
      return { status: "storage-error" };
    }
    if (!this.#validPending(pending, session.accountId, matchId)) return { status: "storage-error" };
    if (pending.kind !== kind || pending.expectedVersion !== expectedVersion || pending.column !== column) {
      return { status: "pending-action", actionId: pending.actionId };
    }
    return this.#sendPending(pending);
  }

  async retry(matchId) {
    const session = await this.#session();
    if (!session) return { status: "sign-in" };
    if (!UUID.test(matchId)) return { status: "invalid-request" };
    let pending;
    try {
      pending = await this.outbox.load(session.accountId, matchId);
    } catch {
      return { status: "storage-error" };
    }
    if (!pending) return { status: "no-pending-action" };
    if (!this.#validPending(pending, session.accountId, matchId)) return { status: "storage-error" };
    return this.#sendPending(pending);
  }

  async discardPending(matchId, actionId) {
    const session = await this.#session();
    if (!session || !UUID.test(matchId) || !UUID.test(actionId)) return false;
    try {
      return await this.outbox.discard(session.accountId, matchId, actionId);
    } catch {
      return false;
    }
  }

  async snapshot(matchId) {
    if (!UUID.test(matchId)) return { status: "invalid-request" };
    const result = await this.#rpc("get_authoritative_match", { p_match_id: matchId });
    if (result.status === "accepted"
      && (result.data?.match_id !== matchId || !Number.isInteger(result.data?.version))) {
      return { status: "retry" };
    }
    return result;
  }

  async list({ limit = 20, beforeCreatedAt = null, beforeMatchId = null } = {}) {
    if (!Number.isInteger(limit) || limit < 1 || limit > 50
      || ((beforeCreatedAt === null) !== (beforeMatchId === null))
      || (beforeMatchId !== null && (!UUID.test(beforeMatchId) || typeof beforeCreatedAt !== "string"))) {
      return { status: "invalid-request" };
    }
    const result = await this.#rpc("list_authoritative_matches", {
      p_limit: limit, p_before_created_at: beforeCreatedAt, p_before_match_id: beforeMatchId,
    });
    return result.status === "accepted" && !Array.isArray(result.data) ? { status: "retry" } : result;
  }

  submitBetaFeedback(id, { category, game, comment, followUp }) {
    return this.#rpc("submit_beta_feedback", {
      p_request_id: id, p_category: category, p_game: game, p_comment: comment, p_follow_up: followUp,
    });
  }

  listBetaFeedback(before = null) {
    return this.#rpc("list_beta_feedback", { p_before: before });
  }

  catalogControls() {
    return this.#rpc("get_my_catalog_controls", {});
  }

  setCatalogActive(gameId, active) {
    return this.#rpc("set_catalog_game_active", { p_game_id: gameId, p_active: active });
  }

  recoveryControls() {
    return this.#rpc("get_my_recovery_controls", {});
  }

  changeRecovery(deviceId, action, version) {
    return this.#rpc("change_my_recovery_control", { p_device_id: deviceId, p_action: action, p_expected_version: version });
  }

  alertPreferences() {
    return this.#rpc("get_my_human_game_alerts", {});
  }

  setAlertPreference(event, channel, enabled) {
    return this.#rpc("set_my_human_game_alert", { p_event: event, p_channel: channel, p_enabled: enabled });
  }

  messages(matchId, before) {
    const args = { p_match_id: matchId };
    if (before) {
      args.p_before_created_at = before.created_at;
      args.p_before_id = before.id;
    }
    return this.#rpc("read_my_match_messages", args);
  }

  hasMyMessage(matchId, id) {
    return this.#rpc("has_my_match_message", { p_match_id: matchId, p_message_id: id });
  }

  sendMessage(matchId, id, body) {
    return this.#rpc("send_human_match_message", { p_match_id: matchId, p_message_id: id, p_body: body });
  }

  lobbies(limit = 50, before) {
    return this.#rpc("list_my_connect_four_lobbies", {
      p_limit: limit, p_before_created_at: before?.created_at ?? null, p_before_match_id: before?.match_id ?? null,
    });
  }

  invite(inviteeId, actionId) {
    if (!UUID.test(inviteeId) || !UUID.test(actionId)) return Promise.resolve({ status: "invalid-request" });
    return this.#rpc("create_match", { p_action_id: actionId, p_game_id: "connect_four",
      p_game_mode: "online", p_invited_users: [inviteeId] });
  }

  withdrawInvitation(matchId) {
    if (!UUID.test(matchId)) return Promise.resolve({ status: "invalid-request" });
    return this.#rpc("withdraw_connect_four_invitation", { p_match_id: matchId });
  }

  declineInvitation(matchId) {
    if (!UUID.test(matchId)) return Promise.resolve({ status: "invalid-request" });
    return this.#rpc("decline_connect_four_invitation", { p_match_id: matchId });
  }

  acceptInvitation(matchId) {
    if (!UUID.test(matchId)) return Promise.resolve({ status: "invalid-request" });
    return this.#rpc("accept_match_invitation", { p_match_id: matchId });
  }

  round1Invitations(action='list', tester) {
    return this.#rpc('round1_invitations', {p_action:action,p_number:tester?.number,p_address:tester?.address});
  }
  reserveTester(email) { return this.#rpc('reserve_beta_tester', { p_email: email }); }
  roundOne(payload) { return this.#rpc('beta_round1', payload); }
  roundOneProgress() { return this.#rpc('beta_round1_progress', {}); }
  resetInbox(id=null) { return this.#rpc('beta_reset_inbox',{p_close:id}); }
  activateBeta() { return this.#rpc('activate_beta_identity', {}); }
  nextQuestion(activity, game) {
    return this.#rpc('next_beta_question', { p_activity: activity, p_game: game });
  }
  answerQuestion(payload) { return this.#rpc('answer_beta_question', payload); }
  feedbackDashboard(options) { return this.#rpc('manage_beta_feedback', options); }
  saveQuestion(payload) { return this.#rpc('save_beta_question', payload); }
  exportFeedback() { return this.#rpc('export_beta_feedback', {}); }

  register({ firstName, lastName, username, preference = "username" }) {
    return this.#rpc("register_player_account", {
      p_first_name: firstName, p_last_name: lastName, p_username: username, p_display_preference: preference,
    });
  }

  account() {
    return this.#rpc("get_my_account", {});
  }

  setDisplayPreference(preference) {
    return this.#rpc("set_my_display_preference", { p_display_preference: preference });
  }

  betaLobby() { return this.#rpc('beta_lobby_overview', {}); }

  findUsername(username) {
    return this.#rpc("find_player_by_username", { p_username: username });
  }

  async listBrowserSaves(accountId) {
    return this.#rpc("list_my_browser_saves", {}, accountId);
  }

  async getMyCloudCheckpoint({ accountId, gameId }) {
    if (!validCloudScope(accountId, gameId)) return { status: "invalid-request" };
    const result = await this.#rpc("get_my_cloud_checkpoint", { p_game_id: gameId }, accountId);
    if (result.status === "accepted") {
      const save = result.data;
      if (save?.game_id !== gameId || !Number.isInteger(save.revision) || save.revision < 0
        || save.revision > 2147483647 || !validCheckpoint(save.schema_version, save.state)
        || (save.revision === 0 ? save.state !== null || save.updated_at !== null
          : typeof save.updated_at !== "string" || !Number.isFinite(Date.parse(save.updated_at)))) {
        return { status: "retry" };
      }
    }
    return result;
  }

  async writeMyCloudCheckpoint({ accountId, gameId, actionId, expectedRevision, schemaVersion, state }) {
    const action = { accountId, gameId, actionId, expectedRevision, schemaVersion, state };
    if (!validCloudAction(action)) return { status: "invalid-request" };
    const payload = captureCheckpoint(schemaVersion, state);
    if (payload === undefined) return { status: "invalid-request" };
    const result = await this.#rpc("write_my_cloud_checkpoint", {
      p_game_id: gameId, p_action_id: actionId, p_expected_revision: expectedRevision,
      p_schema_version: schemaVersion, p_state: payload,
    }, accountId);
    if (result.status === "accepted") {
      const receipt = result.data;
      const emptyDelete = payload === null && expectedRevision === 0 && receipt?.revision === 0;
      if (receipt?.game_id !== gameId || receipt.action_id !== actionId
        || (emptyDelete ? receipt.updated_at !== null
          : receipt.revision !== expectedRevision + 1 || typeof receipt.updated_at !== "string"
            || !Number.isFinite(Date.parse(receipt.updated_at)))) {
        return { status: "retry" };
      }
    }
    return result;
  }

  async submitCloudCheckpoint({ accountId, gameId, expectedRevision, schemaVersion, state }) {
    const action = { accountId, gameId, actionId: this.makeActionId(), expectedRevision, schemaVersion,
      state: captureCheckpoint(schemaVersion, state) };
    if (!validCloudAction(action)) return { status: "invalid-request" };
    if ((await this.#session())?.accountId !== accountId) return { status: "sign-in" };
    let pending;
    try {
      pending = await this.checkpointOutbox.stage(action);
    } catch {
      return { status: "storage-error" };
    }
    if (!validCloudAction(pending) || pending.accountId !== accountId || pending.gameId !== gameId) {
      return { status: "storage-error" };
    }
    if (pending.actionId !== action.actionId) return { status: "pending-action", actionId: pending.actionId };
    return this.#sendCloudCheckpoint(pending);
  }

  async retryCloudCheckpoint({ accountId, gameId }) {
    if (!validCloudScope(accountId, gameId)) return { status: "invalid-request" };
    if ((await this.#session())?.accountId !== accountId) return { status: "sign-in" };
    let pending;
    try {
      pending = await this.checkpointOutbox.load(accountId, gameId);
    } catch {
      return { status: "storage-error" };
    }
    if (!pending) return { status: "no-pending-action" };
    if (!validCloudAction(pending) || pending.accountId !== accountId || pending.gameId !== gameId) {
      return { status: "storage-error" };
    }
    return this.#sendCloudCheckpoint(pending);
  }

  async discardPendingCloudCheckpoint({ accountId, gameId, actionId }) {
    if (!validCloudScope(accountId, gameId) || typeof actionId !== "string" || !UUID.test(actionId)
      || (await this.#session())?.accountId !== accountId) return false;
    try {
      return await this.checkpointOutbox.discard(accountId, gameId, actionId);
    } catch {
      return false;
    }
  }

  async #sendCloudCheckpoint(pending) {
    const result = await this.writeMyCloudCheckpoint(pending);
    if (result.status !== "accepted") return { ...result, actionId: pending.actionId };
    let outboxCleared = false;
    try {
      outboxCleared = await this.checkpointOutbox.discard(pending.accountId, pending.gameId, pending.actionId);
    } catch {
      // The caller can retry the same write if cleanup failed after acknowledgement.
    }
    if ((await this.#session())?.accountId !== pending.accountId) return { status: "sign-in" };
    return { ...result, actionId: pending.actionId, outboxCleared };
  }

  async provisionDevice({ hardwareUid, friendlyName }) {
    if (typeof hardwareUid !== "string" || !/^[A-Za-z0-9][A-Za-z0-9_.:-]{3,127}$/.test(hardwareUid)
      || typeof friendlyName !== "string" || !friendlyName.trim() || friendlyName.trim().length > 64) {
      return { status: "invalid-request" };
    }
    const result = await this.#rpc("admin_provision_device", {
      p_hardware_uid: hardwareUid, p_friendly_name: friendlyName.trim(),
    });
    if (result.status === "accepted" && (!UUID.test(result.data?.device_id)
      || !/^[0-9a-f]{64}$/.test(result.data?.setup_key)
      || !Number.isFinite(Date.parse(result.data?.expires_at)))) return { status: "retry" };
    return result;
  }

  confirmDevicePairing({ hardwareUid, displayCode, friendlyName = null }) {
    const code = typeof displayCode === "string" ? displayCode.replace(/[- ]/g, "").toLowerCase() : "";
    if (typeof hardwareUid !== "string" || !/^[A-Za-z0-9][A-Za-z0-9_.:-]{3,127}$/.test(hardwareUid)
      || !/^[0-9a-f]{16}$/.test(code) || (friendlyName !== null && typeof friendlyName !== "string")) {
      return Promise.resolve({ status: "invalid-request" });
    }
    return this.#rpc("confirm_device_pairing", {
      p_hardware_uid: hardwareUid, p_display_code: code, p_friendly_name: friendlyName,
    });
  }

  revokeDevicePairing(deviceId) {
    if (!UUID.test(deviceId)) return Promise.resolve({ status: "invalid-request" });
    return this.#rpc("revoke_device_pairing", { p_device_id: deviceId });
  }

  async listMyPairedDevices({ limit = 20, beforeDeviceId = null } = {}) {
    if (!Number.isInteger(limit) || limit < 1 || limit > 50
      || (beforeDeviceId !== null && !UUID.test(beforeDeviceId))) return { status: "invalid-request" };
    const result = await this.#rpc("list_my_paired_devices", {
      p_limit: limit, p_before_device_id: beforeDeviceId,
    });
    return result.status === "accepted" && !Array.isArray(result.data) ? { status: "retry" } : result;
  }

  #validPending(pending, accountId, matchId) {
    return !!pending && pending.accountId === accountId && pending.matchId === matchId && validAction(pending);
  }

  async #session() {
    try {
      const { accountId, accessToken } = (await this.getSession()) ?? {};
      return UUID.test(accountId) && sessionSubject(accessToken) === accountId ? { accountId, accessToken } : null;
    } catch {
      return null;
    }
  }

  async #sendPending(action) {
    const request = {
      p_match_id: action.matchId, p_action_id: action.actionId, p_expected_version: action.expectedVersion,
    };
    if (action.kind === "move") request.p_command = { column: action.column };
    const result = await this.#rpc(MATCH_RPC[action.kind], request, action.accountId);
    if (result.status === "sign-in") return result;
    if (result.status !== "accepted") return { ...result, actionId: action.actionId };

    const ack = result.data;
    if (ack?.match_id !== action.matchId || ack.action_id !== action.actionId
      || ack.version !== action.expectedVersion + 1) return { status: "retry", actionId: action.actionId };

    let outboxCleared = false;
    try {
      outboxCleared = await this.outbox.discard(action.accountId, action.matchId, action.actionId);
    } catch {
      // The receipt is still valid. The next retry can recover the same receipt.
    }
    if ((await this.#session())?.accountId !== action.accountId) return { status: "sign-in" };
    return { ...result, actionId: action.actionId, outboxCleared };
  }

  async #rpc(name, request, expectedAccount) {
    const session = await this.#session();
    if (!session || (expectedAccount && session.accountId !== expectedAccount)) return { status: "sign-in" };
    try {
      const response = await this.fetch(`${this.origin}/rest/v1/rpc/${name}`, {
        method: "POST",
        redirect: "error",
        credentials: "omit",
        cache: "no-store",
        signal: AbortSignal.timeout(8000),
        headers: {
          "Content-Type": "application/json",
          apikey: this.publishableKey,
          Authorization: `Bearer ${session.accessToken}`,
        },
        body: JSON.stringify(request),
      });
      const data = await response.json().catch(() => undefined);
      if ((await this.#session())?.accountId !== session.accountId) return { status: "sign-in" };
      if (response.ok && data !== undefined) return { status: "accepted", data };
      if (name === "change_my_recovery_control" && data?.code === "PT409") return { status: "refresh-device" };
      if (name === "write_my_cloud_checkpoint" && data?.code === "PT409") return { status: "refresh-save" };
      if (data?.code === "40001") return { status: "refresh-match" };
      if (response.status === 401) return { status: "sign-in" };
      if (response.status === 403) return { status: "access-denied" };
      if (["22023", "23505", "55000"].includes(data?.code)) return { status: "rejected", code: data.code };
      return { status: "retry" };
    } catch {
      if ((await this.#session())?.accountId !== session.accountId) return { status: "sign-in" };
      return { status: "retry" };
    }
  }
}
