import config from './online-config.js';
import { matchStatus, playCell } from './practice-rules.js';

const root = document.querySelector('#online-table');
if (config.projectUrl && config.publishableKey) startOnline();

function startOnline() {
  const get = (id) => root.querySelector('#' + id);
  const signIn = get('online-sign-in');
  if (config.stagingPasswordAuth) {
    const passwordField = get('online-password-field');
    passwordField.hidden = false;
    passwordField.querySelector('input').required = true;
    get('online-sign-in-button').textContent = 'Sign in to staging';
  }
  const verify = get('online-verify');
  const controls = get('online-controls');
  const find = get('online-find');
  const cancel = get('online-cancel');
  const retry = get('online-retry');
  const board = get('online-board');
  const status = get('online-status');
  let pairingForm;
  if (config.stagingPasswordAuth) {
    pairingForm = document.createElement('form');
    pairingForm.innerHTML = '<label>Console pairing code <input name="code" autocomplete="off" maxlength="11" required></label> <button type="submit">Pair console</button><p role="status"></p>';
    pairingForm.hidden = true;
    controls.after(pairingForm);
  }
  const sessionKey = 'amuslate-online:' + config.projectUrl;
  const queueKey = sessionKey + ':queue';
  const pendingKey = sessionKey + ':move';
  const queueWindowMs = 120000;
  let token = sessionStorage.getItem(sessionKey);
  let email = '';
  let match;
  let waiting = false;
  let busy = false;
  let pending;

  const cells = ['Top left', 'Top center', 'Top right', 'Middle left', 'Center',
    'Middle right', 'Bottom left', 'Bottom center', 'Bottom right'].map((label, index) => {
    const cell = document.createElement('button');
    cell.type = 'button';
    cell.dataset.position = label;
    cell.addEventListener('click', () => run(() => move(index)));
    board.append(cell);
    return cell;
  });

  async function request(path, data, authorized = false) {
    const headers = { apikey: config.publishableKey, 'Content-Type': 'application/json' };
    if (authorized) headers.Authorization = 'Bearer ' + token;
    const response = await fetch(config.projectUrl + path, {
      method: 'POST', headers, body: JSON.stringify(data), signal: AbortSignal.timeout(10000),
    });
    if (!response.ok) {
      if (authorized && response.status === 401) {
        endSession();
        throw new Error('Session expired. Sign in again to resume your match.');
      }
      throw new Error(authorized ? 'Could not sync the match. Try again.' : 'Sign-in failed. Check your email or code and try again.');
    }
    if (response.status !== 204) return response.json();
  }

  const rpc = (name, args) => request('/rest/v1/rpc/amuslate_ttt_' + name, args, true);

  function render() {
    signIn.hidden = Boolean(token) || Boolean(email);
    verify.hidden = Boolean(token) || !email;
    controls.hidden = !token;
    if (pairingForm) pairingForm.hidden = !token;
    find.hidden = waiting || Boolean(match && !match.completed);
    find.textContent = match?.completed ? 'Find another opponent' : 'Find opponent';
    cancel.hidden = !waiting;
    retry.hidden = !pending || !match;
    board.hidden = !match;
    for (const button of root.querySelectorAll('button')) button.disabled = busy;
    if (!match) return;
    const mark = match.seat === 0 ? 'X' : 'O';
    const outcome = matchStatus(match.board);
    cells.forEach((cell, index) => {
      const taken = match.board[index] !== '-';
      cell.textContent = taken ? match.board[index] : '';
      cell.setAttribute('aria-label', cell.dataset.position + (taken ? ', ' + match.board[index] : ', empty'));
      cell.disabled = busy || Boolean(pending) || match.completed || match.active_seat !== match.seat || taken;
    });
    status.textContent = pending ? 'Saved move awaiting confirmation.' :
      outcome.winner ? outcome.winner + ' wins.' : outcome.draw ? 'Draw.' :
      (match.active_seat === match.seat ? 'Your turn' : 'Opponent’s turn') + ' · You are ' + mark;
  }
  pairingForm?.addEventListener('submit', async (event) => {
    event.preventDefault();
    const code = new FormData(pairingForm).get('code')?.toString().replace(/[- ]/g, '').toUpperCase();
    const notice = pairingForm.querySelector('[role="status"]');
    if (!code || !/^[0-9A-F]{10}$/.test(code)) {
      notice.textContent = 'Enter the code shown on the console.';
      return;
    }
    try {
      const response = await fetch(config.projectUrl + '/functions/v1/console-pair', {
        method: 'POST', signal: AbortSignal.timeout(10000),
        headers: { apikey: config.publishableKey, Authorization: 'Bearer ' + token, 'Content-Type': 'application/json' },
        body: JSON.stringify({ action: 'approve', code }),
      });
      if (!response.ok) throw new Error('Approval failed');
      pairingForm.reset();
      notice.textContent = 'Approved. Check your AmuSlate.';
    } catch {
      notice.textContent = 'Could not pair. Check the code and your sign-in, then try again.';
    }
  });

  async function run(action) {
    if (busy) return;
    busy = true;
    render();
    let message;
    try {
      await action();
    } catch (error) {
      message = error instanceof TypeError ? 'Connection unavailable. Try again.' : error.message;
    } finally {
      busy = false;
      render();
      if (message) status.textContent = message;
    }
  }

  function endSession() {
    sessionStorage.removeItem(sessionKey);
    sessionStorage.removeItem(queueKey);
    token = null;
    email = '';
    waiting = false;
    match = undefined;
    clearPending();
  }

  function clearPending() {
    pending = undefined;
    sessionStorage.removeItem(pendingKey);
  }

  function restorePending() {
    let action;
    try {
      action = JSON.parse(sessionStorage.getItem(pendingKey));
    } catch {
      clearPending();
      return;
    }
    if (!action) return;
    const nextBoard = action.p_public_state?.board;
    if (action.p_match_id !== match.match_id || action.p_expected_version !== match.version ||
        match.completed || match.active_seat !== match.seat ||
        action.p_next_active_seat !== 1 - match.seat ||
        typeof action.p_action_id !== 'string' || !action.p_action_id ||
        typeof nextBoard !== 'string' || nextBoard === match.board ||
        !cells.some((_, index) => playCell(match.board, index) === nextBoard)) {
      clearPending();
      return;
    }
    pending = action;
  }

  async function load(matchId) {
    match = await rpc('board', { p_match_id: matchId });
    sessionStorage.setItem(sessionKey + ':match', match.match_id);
    restorePending();
  }

  async function queue(startNew = false) {
    const result = await rpc('matchmake', { p_cancel: false, p_new: startNew });
    if (result.status === 'waiting') {
      waiting = true;
      match = undefined;
      clearPending();
      sessionStorage.removeItem(sessionKey + ':match');
      sessionStorage.setItem(queueKey, String(Date.now() + queueWindowMs));
      status.textContent = 'Waiting for an opponent…';
    } else if (result.status === 'matched') {
      await load(result.match_id);
      waiting = false;
      sessionStorage.removeItem(queueKey);
    }
  }

  async function move(index) {
    if (!match || pending || match.completed || match.active_seat !== match.seat) return;
    const nextBoard = playCell(match.board, index);
    if (nextBoard === match.board) return;
    // If the response was lost, retry the same action ID until the board advances.
    const action = {
      p_match_id: match.match_id, p_action_id: crypto.randomUUID(),
      p_expected_version: match.version, p_public_state: { board: nextBoard },
      p_next_active_seat: 1 - match.seat,
    };
    sessionStorage.setItem(pendingKey, JSON.stringify(action));
    pending = action;
    await sendPending();
  }

  async function sendPending() {
    if (!pending || !match) return;
    const attemptedVersion = pending.p_expected_version;
    try {
      await rpc('move', pending);
    } catch (error) {
      if (token) {
        await load(match.match_id);
        if (match.version > attemptedVersion) return;
      }
      throw error;
    }
    await load(match.match_id);
  }

  signIn.addEventListener('submit', (event) => {
    event.preventDefault();
    run(async () => {
      const address = new FormData(signIn).get('email');
      if (config.stagingPasswordAuth) {
        const password = new FormData(signIn).get('password');
        const session = await request('/auth/v1/token?grant_type=password', { email: address, password });
        startSession(session);
        signIn.reset();
        return;
      }
      await request('/auth/v1/otp', { email: address, create_user: true });
      email = address;
      status.textContent = 'Check your email for the sign-in code.';
    });
  });
  verify.addEventListener('submit', (event) => {
    event.preventDefault();
    run(async () => {
      const code = new FormData(verify).get('code').trim();
      const session = await request('/auth/v1/verify', { email, token: code, type: 'email' });
      startSession(session);
      verify.reset();
    });
  });

  function startSession(session) {
    token = session.access_token;
    sessionStorage.setItem(sessionKey, token);
    status.textContent = 'Signed in. Find an opponent to start.';
  }
  get('online-change-email').addEventListener('click', () => {
    email = '';
    verify.reset();
    status.textContent = '';
    render();
  });
  find.addEventListener('click', () => run(() => queue(Boolean(match?.completed))));
  retry.addEventListener('click', () => run(sendPending));
  cancel.addEventListener('click', () => run(async () => {
    const result = await rpc('matchmake', { p_cancel: true });
    if (result.status === 'matched') await load(result.match_id);
    else status.textContent = 'Left the queue.';
    waiting = false;
    sessionStorage.removeItem(queueKey);
  }));
  get('online-sign-out').addEventListener('click', () => run(async () => {
    await request('/auth/v1/logout?scope=local', {}, true);
    sessionStorage.removeItem(sessionKey + ':match');
    endSession();
    status.textContent = 'Signed out.';
  }));

  root.hidden = false;
  waiting = Boolean(token) && Number(sessionStorage.getItem(queueKey)) > Date.now();
  if (waiting) status.textContent = 'Waiting for an opponent…';
  else sessionStorage.removeItem(queueKey);
  render();
  const existingMatch = sessionStorage.getItem(sessionKey + ':match');
  if (waiting) run(() => queue());
  else if (token && existingMatch) run(() => load(existingMatch));
  setInterval(() => {
    if (!token || document.hidden || busy) return;
    if (waiting) run(() => queue());
    else if (match && !match.completed && match.active_seat !== match.seat) run(() => load(match.match_id));
  }, 3000);
}
