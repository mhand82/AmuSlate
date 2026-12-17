import { authRequest, browserSession } from './browser-session.mjs';
import { createTables } from './tables.mjs';
let remembered, tables;
import { createLobby } from './lobby.mjs';
import { betaPortal } from './beta-portal.mjs';
import { AmuslateOnlineClient, IndexedDbMatchOutbox } from './online-client.mjs';
import { createSessionFetch } from './session-fetch.mjs';

const byId = id => document.getElementById(id);
const status = byId('online-status');
const credentials = byId('credentials');
const profile = byId('profile');
const matchPageSize = 10;
let nextMatchPage, nextLobbyPage;
let pendingMessage, pendingFeedback, feedbackCursor;
let watchTimer, watching = false, taskGeneration = 0;
let composerMatchId;
let config, session, client, match, registered = false, busy = false;

let lobby, beta, resumed = false;
let startTimer;
function clearMatch(retainComposer = false) {
  clearInterval(startTimer);
  if (!retainComposer) {
    stopWatching();
    composerMatchId = null;
    byId('send-message').reset();
  }
  match = null;
  byId('quit-match').hidden = true;
  byId('end-match').hidden = true;
  byId('messages').replaceChildren();
  byId('older-messages').hidden = true;
  byId('arena').hidden = true;
  byId('watch-label').hidden = true;
  byId('online-board').replaceChildren();
  byId('turn-info').textContent = '';
  byId('disc-seats').textContent = '';
}

const onlinePage = byId('matches-title').closest('section');
function showAccountView() {
  if (onlinePage.hidden) return;
  const account = ['#account','#beta-feedback'].includes(location.hash);
  const admin = location.hash === '#beta-admin';
  document.body.classList.toggle('admin-view', admin);
  document.body.classList.toggle('matches-view', !account && !admin);
  const adminLink = document.querySelector('.admin-nav');
  adminLink.removeAttribute('aria-current');
  document.body.classList.toggle('account-view', account);
  byId('matches-title').textContent = admin ? 'Admin' : account ? 'My account' : 'Online matches';
  document.title = byId('matches-title').textContent + ' | Amuslate';
  byId('account-details').hidden = !account;
  byId('beta-signout').hidden = !account;
  byId('account-help').hidden = !account || Boolean(session);
  const online = byId('matches-link'), personal = byId('account-link');
  (account ? online : personal).removeAttribute('aria-current');
  (admin ? adminLink : account ? personal : online).setAttribute('aria-current', 'page');
}

function signOut(expired = true) {
  if (expired && session?.loginId) void remembered.clear(session).catch(() => {});
  tables?.stop();
  tables = null;
  lobby?.stop();
  lobby = null;
  byId('account-email').textContent = '';
  byId('account-type').textContent = '';
  byId('account-dashboard').hidden = true;
  byId('account-help').hidden = !config?.inviteOnly || location.hash !== '#account';
  beta?.reset();
  beta = null;
  resumed = false;
  byId('beta-account').hidden = true;
  nextLobbyPage = null;
  byId('older-lobbies').hidden = true;
  nextMatchPage = null;
  byId('older-matches').hidden = true;
  pendingMessage = null;
  pendingFeedback = null;
  feedbackCursor = null;
  byId('beta-feedback-form').reset();
  byId('beta-feedback').open = false;
  byId('beta-feedback-status').textContent = '';
  byId('beta-inbox-items').replaceChildren();
  byId('beta-inbox').hidden = true;
  byId('beta-inbox-older').hidden = true;
  byId('account-link').classList.remove('signed-in');
  session = null;
  credentials.reset();
  profile.reset();
  byId('unavailable-profile').hidden = true;
  byId('alert-options').replaceChildren();
  byId('retry-alerts').hidden = true;
  byId('device-controls').replaceChildren();
  byId('catalog-controls').replaceChildren();
  byId('owner-catalog').hidden = true;
  byId('invite-form').reset();
  byId('pair-form').reset();
  byId('pair-console').open = false;
  byId('lobbies').replaceChildren();
  registered = false;
  clearMatch();
  byId('match-list').replaceChildren();
  credentials.hidden = false;
  byId('member').hidden = true;
}

function accepted(result) {
  if (result.status === 'accepted') return result.data;
  if (result.status === 'sign-in') signOut();
  throw new Error({
    'sign-in': 'Sign in to continue.',
    'access-denied': 'Access to this action was denied.',
    'pending-action': 'Another match action is pending. Reconnect to finish it before playing again.',
    'refresh-match': 'The match changed. Reconnect for the latest board.',
    'rejected': 'The server declined that change.',
  }[result.status] ?? 'Could not confirm the request. Reconnect and try again.');
}

async function task(work, focusBoard = false) {
  if (busy) return;
  const origin = document.activeElement;
  const keyboardAction = origin?.matches(':focus-visible');
  let nextFocus;
  busy = true;
  taskGeneration++;
  byId('member').inert = true;
  credentials.inert = true;
  try { nextFocus = await work(); }
  catch (error) { status.textContent = error.message; }
  finally {
    byId('member').inert = false;
    credentials.inert = false;
    busy = false;
    if (keyboardAction && (document.activeElement === document.body || document.activeElement === origin)) {
      let target = nextFocus instanceof HTMLElement ? nextFocus : origin;
      if (!session) target = credentials.elements.email;
      else if (focusBoard) target = byId('arena').hidden ? byId('refresh') :
        byId('online-board').querySelector('button:enabled') ?? byId('retry');
      if (target?.isConnected && target.getClientRects().length) target.focus();
    }
  }
}

function auth(path, body, token) { return authRequest(config,path,body,token); }

const fetchWithSession = createSessionFetch({
  getSession: () => session,
  renew: refreshToken => auth('token?grant_type=refresh_token', { refresh_token: refreshToken }),
});

// Keep only the acknowledgement ID in this tab. Message text stays in the form
// and the server checks ownership and payload when a submission is retried.
function messageReceipt(matchId, value) {
  const key = 'amuslate-message/' + session.accountId + '/' + matchId;
  try {
    if (value === null) sessionStorage.removeItem(key);
    else if (value) sessionStorage.setItem(key, value);
    return sessionStorage.getItem(key);
  } catch {
    return pendingMessage?.matchId === matchId ? pendingMessage.id : null;
  }
}

function previousMatch(id) {
  const key = 'amuslate-last-match/' + session.accountId;
  try {
    if (id === null) localStorage.removeItem(key);
    else if (id) localStorage.setItem(key, id);
    return localStorage.getItem(key);
  } catch { return null; }
}

async function refreshAfterLobbyAction(result, message) {
  if (result.status !== 'retry') accepted(result);
  await list();
  if (result.status === 'retry') {
    status.textContent = byId('lobby-warning').hidden
      ? 'Request interrupted. Review your updated matches.'
      : 'Request interrupted. Refresh matches to check pending invitations.';
  } else if (message) status.textContent = message;
}

async function list() {
  clearMatch();
  if (location.hash === '#play-connect_four') {
    history.replaceState(null, '', '#online');
    showAccountView();
  }
  byId('resume').hidden = !previousMatch();
  byId('match-list').replaceChildren();
  nextLobbyPage = null;
  byId('older-lobbies').hidden = true;
  nextMatchPage = null;
  byId('older-matches').hidden = true;
  byId('lobbies').replaceChildren();
  await appendLobbyPage();
  await appendMatchPage();
  await lobby?.refresh();
}

async function appendLobbyPage() {
  const pending = byId('lobbies');
  const invitations = await client.lobbies(matchPageSize, nextLobbyPage);
  byId('lobby-warning').hidden = invitations.status !== 'retry';
  if (invitations.status === 'retry') {
    status.textContent = 'Could not load pending invitations.';
    return;
  }
  const lobbies = accepted(invitations);
  for (const lobby of lobbies) {
    const item = document.createElement('li');
    item.textContent = 'Connect Four · ' + lobby.match_id.slice(0,8) + ' ';
    if (lobby.invited_by) item.append('Invitation from ' + lobby.invited_by + ' ');
    if (lobby.invited_username) item.append('Invitation to ' + lobby.invited_username + ' ');
    if (lobby.seat_status === 'invited' || lobby.can_start) {
      const button = document.createElement('button');
      const start = lobby.can_start;
      button.textContent = start ? 'Start match' : 'Accept invitation';
      button.onclick = () => task(async () => {
        const result = start
          ? await client.submit({ matchId: lobby.match_id, kind: 'start', expectedVersion: lobby.version })
          : await client.acceptInvitation(lobby.match_id);
        if (config.tables && result.status === 'accepted') await reconnect(lobby.match_id);
        else await refreshAfterLobbyAction(result);
      }, true);
      item.append(button);
      if (!start) {
        const decline = document.createElement('button');
        decline.textContent = 'Decline invitation';
        decline.onclick = () => task(async () => {
          if (!confirm('Decline this Connect Four invitation?')) return;
          await refreshAfterLobbyAction(await client.declineInvitation(lobby.match_id), 'Invitation declined.');
        });
        item.append(decline);
      }
    } else {
      item.append('Waiting for the other player.');
    }
    if (lobby.can_withdraw) {
      const withdraw = document.createElement('button');
      withdraw.textContent = 'Withdraw invitation';
      withdraw.onclick = () => task(async () => {
        if (!confirm('Withdraw this Connect Four invitation?')) return;
        const result = await client.withdrawInvitation(lobby.match_id);
        if (result.status === 'rejected' && result.code === '55000') {
          await list();
          status.textContent = 'Invitation changed. Review your updated matches.';
        } else await refreshAfterLobbyAction(result, 'Invitation withdrawn.');
      });
      item.append(withdraw);
    }
    pending.append(item);
  }
  nextLobbyPage = lobbies.length === matchPageSize ? lobbies.at(-1) : null;
  byId('older-lobbies').hidden = !nextLobbyPage;
  status.textContent = lobbies.length ? 'Pending invitations updated.' : 'No more pending invitations.';
}

function matchLabel(row) {
  const opponent = row.opponent_display_name ?? row.seats?.find(seat => seat.seat_index !== row.your_seat)?.display_name;
  const label = 'Connect Four · ' + row.status + ' · ' + row.match_id.slice(0,8) + (opponent ? ' · ' + opponent : '');
  if (row.status !== 'active' || ![0,1].includes(row.active_seat) || ![0,1].includes(row.your_seat)) return label;
  return label + (row.active_seat === row.your_seat ? ' · Your turn' : ' · Waiting for opponent');
}

async function appendMatchPage() {
  const matchList = byId('match-list');
  const rows = accepted(await client.list({ limit: matchPageSize, ...nextMatchPage }));
  for (const row of rows.filter(row => row.game_id === 'connect_four')) {
    const item = document.createElement('li');
    const button = document.createElement('button');
    button.id = 'match-' + row.match_id;
    button.textContent = matchLabel(row);
    button.onclick = () => task(async () => { await reconnect(row.match_id); resumed = true; }, true);
    item.append(button);
    matchList.append(item);
  }
  const last = rows.at(-1);
  nextMatchPage = rows.length === matchPageSize
    ? {beforeCreatedAt: last.created_at, beforeMatchId: last.match_id} : null;
  byId('older-matches').hidden = !nextMatchPage;
  if (!byId('lobby-warning').hidden) {
    status.textContent = 'Match list updated. Pending matches are unavailable.';
    return;
  }
  status.textContent = tables?.unified() ? '' : 'Your matches are up to date.';
}

async function acceptedSeatResult(result) {
  if (result.status === 'access-denied') {
    previousMatch(null);
    pendingMessage = null;
    await list();
  }
  return accepted(result);
}

async function acceptedMatchCommand(id, result) {
  if (result.status === 'access-denied') {
    // This command received a definitive refusal. Another tab may already have
    // removed it. Only discard the receipt belonging to this exact command.
    await client.discardPending(id, result.actionId);
  }
  return acceptedSeatResult(result);
}

async function reconnect(id) {
  const entering = byId('arena').hidden;
  clearMatch(composerMatchId === id);
  composerMatchId = id;
  byId('send-message').hidden = true;
  byId('turn-info').textContent = 'Waiting for the latest board.';
  byId('retry').onclick = () => task(() => reconnect(id), true);
  byId('arena').hidden = false;
  if (entering && config.tables) {
    byId('arena').classList.add('game-page');
    history.pushState(null, '', '#play-connect_four');
    document.title = 'Connect Four | Amuslate';
    window.scrollTo(0, 0);
  }
  previousMatch(id);
  const receipt = await client.retry(id);
  if (receipt.status === 'accepted' && ['last_human_departed','replaced_with_intermediate_ai'].includes(receipt.data?.action)) {
    previousMatch(null);
    await list();
    status.textContent = 'You left the match.';
    return;
  }
  if (['refresh-match','rejected','access-denied'].includes(receipt.status)) {
    // The server definitively rejected this exact command. Read current state before another move.
    if (!await client.discardPending(id, receipt.actionId)) throw new Error('Could not clear the declined move.');
  } else if (!['accepted','no-pending-action'].includes(receipt.status)) {
    accepted(receipt);
  }
  const result = await client.snapshot(id);
  const snapshot = await acceptedSeatResult(result);
  // The invited seat can join before the host starts the first turn.
  if (snapshot.status === 'pending') {
    paintBoard({...snapshot, public_state: {board: Array(42).fill(0)}});
    byId('turn-info').textContent = 'Waiting for the host to start Connect Four.';
    status.textContent = 'Invitation accepted.';
    let checking = false;
    startTimer = setInterval(async () => {
      if (busy || checking || document.hidden || onlinePage.hidden) return;
      checking = true;
      try {
        const next = await client.snapshot(id);
        if (busy || match?.match_id !== id || match.status !== 'pending') return;
        if (next.status === 'accepted' && next.data.status === 'active')
          await task(() => reconnect(id), true);
        else if (next.status === 'access-denied' ||
                 (next.status === 'accepted' && next.data.status !== 'pending'))
          await task(list);
      } finally { checking = false; }
    }, 5000);
    return;
  }
  validateBoard(snapshot);
  const messageResult = await client.messages(id);
  let chatUnavailable = messageResult.status === 'retry';
  const messages = chatUnavailable ? [] : await acceptedSeatResult(messageResult);
  const awaiting = messageReceipt(id);
  let delivered = awaiting && messages.some(message => message.mine && message.id === awaiting);
  if (awaiting && !delivered && messages.length >= 50) {
    const lookup = await client.hasMyMessage(id, awaiting);
    if (lookup.status === 'retry') chatUnavailable = true;
    else delivered = await acceptedSeatResult(lookup) === true;
  }
  if (delivered) messageReceipt(id, null);
  const composer = byId('send-message').elements.body;
  if (delivered && pendingMessage?.matchId === id && composer.value.trim() === pendingMessage.body) {
    composer.value = '';
  }
  if (delivered || pendingMessage?.matchId !== id) pendingMessage = null;
  const opponent = snapshot.seats.find(seat =>
    seat.seat_index !== snapshot.your_seat && seat.status === 'active' && !seat.is_ai);
  const older = byId('older-messages');
  function prependMessages(rows) {
    const items = rows.map(message => {
      const item = document.createElement('li');
      item.textContent = (message.mine ? 'You' : (opponent?.display_name ?? 'Opponent')) + ' · ' + (message.body ?? message.quick_reply_code);
      return item;
    });
    byId('messages').prepend(...items);
    older.hidden = rows.length < 50;
  }
  prependMessages(messages);
  let earliest = messages[0];
  older.onclick = () => task(async () => {
    const result = await client.messages(id, earliest);
    const rows = await acceptedSeatResult(result);
    prependMessages(rows);
    earliest = rows[0];
    status.textContent = rows.length ? 'Older messages loaded.' : 'You reached the first message.';
    const first = byId('messages').firstElementChild;
    if (first) first.tabIndex = -1;
    return first;
  });
  if (snapshot.status !== 'active' || !opponent) composer.value = '';
  byId('send-message').hidden = chatUnavailable || snapshot.status !== 'active' || !opponent;
  paintBoard(snapshot);
  status.textContent = chatUnavailable
    ? 'Board updated. Match messages are unavailable. Reconnect to load them.'
    : delivered ? 'Your last message was delivered.' : 'Match updated.';
}

function validateBoard(snapshot) {
  const state = snapshot.public_state;
  if (snapshot.engine_id !== 'connect_four' || snapshot.rules_version !== 1 ||
      !Array.isArray(state?.board) || state.board.length !== 42 || !state.board.every(v => [0,1,2].includes(v))) {
    throw new Error('This match format is unavailable.');
  }
}

function paintBoard(snapshot) {
  const id = snapshot.match_id;
  const state = snapshot.public_state;
  match = snapshot;
  lobby?.viewed(snapshot);
  byId('online-board').replaceChildren();
  const entry = byId('match-' + id);
  if (entry) entry.textContent = matchLabel(snapshot);
  const seat = index => snapshot.seats.find(s => s.seat_index === index)?.display_name ?? 'Player ' + (index + 1);
  byId('disc-seats').textContent = ['Dark', 'Light'].map((color, index) =>
    color + ' · ' + seat(index) + (snapshot.your_seat === index ? ' (you)' : '')).join(' / ');
  byId('turn-info').textContent = snapshot.status === 'active' ? seat(snapshot.active_seat) + ' to play.'
    : state.outcome === 'win' ? seat(state.winner_seat) + ' wins.'
    : state.outcome === 'draw' ? 'Draw.' : 'Match ' + snapshot.status + '.';
  for (let column = 0; column < 7; column++) {
    const button = document.createElement('button');
    const discs = [];
    for (let row = 5; row >= 0; row--) {
      const value = state.board[row * 7 + column];
      const cell = document.createElement('span');
      cell.className = ['', 'dark-disc', 'light-disc'][value];
      if (value) discs.unshift(value === 1 ? 'dark' : 'light');
      button.append(cell);
    }
    button.setAttribute('aria-label', 'Column ' + (column + 1) + ', ' + (discs.join(', ') || 'empty'));
    button.disabled = snapshot.status !== 'active' || snapshot.active_seat !== snapshot.your_seat || discs.length === 6;
    button.onclick = () => task(async () => {
      const move = await client.submit({ matchId: id, kind: 'move', expectedVersion: snapshot.version, column });
      if (tables) window.AmuslateHaptics.effect(move.status === 'accepted' ? 14 : 47);
      if (move.status !== 'accepted') {
        for (const target of byId('online-board').children) target.disabled = true;
        await acceptedMatchCommand(id, move);
      }
      await reconnect(id);
    }, true);
    byId('online-board').append(button);
  }
  byId('quit-match').hidden = snapshot.status !== 'active';
  byId('end-match').hidden = snapshot.can_cancel !== true;
  byId('watch-label').hidden = snapshot.status !== 'active';
  if (snapshot.status !== 'active') stopWatching();
  if (beta && snapshot.seats.some(s=>s.is_ai)) {
    byId('disc-seats').textContent += ' · Bot is AI controlled';
  }
}

function stopWatching() {
  byId('watch-turn').checked = false;
  clearInterval(watchTimer);
}

async function checkOpponentTurn() {
  const current = match;
  const generation = taskGeneration;
  const watch = byId('watch-turn');
  if (watching || busy || document.hidden || onlinePage.hidden || !watch.checked || current?.status !== 'active' ||
      current.active_seat === current.your_seat) return;
  watching = true;
  try {
    const result = await client.snapshot(current.match_id);
    if (document.hidden || onlinePage.hidden || !watch.checked || generation !== taskGeneration || match !== current) return;
    if (result.status === 'retry') {
      status.textContent = 'Opponent update unavailable. Checking again while you wait.';
      return;
    }
    if (result.status !== 'accepted') {
      stopWatching();
      await task(() => acceptedSeatResult(result));
      return;
    }
    if (result.data.version <= current.version) return;
    validateBoard(result.data);
    paintBoard(result.data);
    if (match.status !== 'active' || !match.seats.some(s => s.seat_index !== match.your_seat && s.status === 'active' && !s.is_ai)) {
      byId('send-message').reset();
      byId('send-message').hidden = true;
    }
    status.textContent = 'Board updated from the server.';
  } catch {
    status.textContent = 'Could not update the board. Reconnect to match.';
  } finally {
    watching = false;
  }
}

byId('watch-turn').onchange = event => {
  clearInterval(watchTimer);
  if (event.target.checked) {
    watchTimer = setInterval(checkOpponentTurn, 15000);
    void checkOpponentTurn();
  }
};

async function loadOwnerControls() {
  const controls = byId('device-controls');
  controls.replaceChildren();
  byId('catalog-controls').replaceChildren();
  byId('owner-catalog').hidden = true;
  const result = await client.recoveryControls();
  const devices = result.status === 'retry' ? null : accepted(result);
  if (!devices?.length) controls.textContent = devices ? 'No paired consoles.' : 'Console settings are unavailable. Refresh consoles to try again.';
  for (const device of devices ?? []) {
    const group = document.createElement('fieldset');
    const name = document.createElement('legend');
    name.textContent = device.name;
    const summary = document.createElement('p');
    summary.textContent = [
      device.consent ? 'Recovery location enabled.' : 'Recovery location off.',
      device.lost ? 'Marked lost.' : '',
      device.requested ? 'Location requested for the next wake.' : '',
    ].filter(Boolean).join(' ');
    group.append(name, summary);
    function action(label, value) {
      const button = document.createElement('button');
      button.textContent = label;
      button.onclick = () => task(async () => {
        const result = await client.changeRecovery(device.id, value, device.version);
        if (!['refresh-device','retry'].includes(result.status)) accepted(result);
        const current = await loadOwnerControls();
        if (!current) {
          status.textContent = 'Refresh consoles to check the recovery settings.';
          return;
        }
        status.textContent = result.status === 'accepted' ? 'Console settings updated.' :
          'Console settings reloaded. Review their current state.';
      });
      group.append(button);
    }
    action(device.consent ? 'Turn off recovery location' : 'Allow recovery location', device.consent ? 'disable' : 'enable');
    if (device.consent && !device.requested) action('Request location on next wake', 'once');
    if (device.consent && !device.lost) action('Mark lost', 'lost');
    if (device.lost || device.requested) action(device.lost ? 'Mark found' : 'Cancel location request', 'found');
    const unpair = document.createElement('button');
    unpair.textContent = 'Unpair console';
    unpair.onclick = () => task(async () => {
      if (!confirm('Unpair ' + device.name + ' from your account and turn off its recovery location?')) return;
      const result = await client.revokeDevicePairing(device.id);
      if (result.status !== 'retry' && accepted(result) !== true) throw new Error('Could not confirm unpairing.');
      const current = await loadOwnerControls();
      status.textContent = !current ? 'Refresh consoles to check whether this console is still paired.' : current.some(row => row.id === device.id)
        ? 'This console is still paired. Review its settings before trying again.' : 'Console unpaired.';
    });
    group.append(unpair);
    controls.append(group);
  }
  await loadCatalog();
  return devices;
}

async function loadCatalog(selectedId = byId('catalog-game')?.value ?? 'connect_four') {
  const catalog = byId('catalog-controls');
  catalog.replaceChildren();
  const availability = await client.catalogControls();
  const games = availability.status === 'retry' ? null : accepted(availability);
  byId('owner-catalog').hidden = !Array.isArray(games);
  beta?.owner(Array.isArray(games));
  if (beta) {
    byId('account-type').textContent = Array.isArray(games) ? 'Site owner' : 'Beta player';
    byId('account-dashboard').hidden = !Array.isArray(games);
  }
  if (!games?.length) return games;
  const label = document.createElement('label');
  label.textContent = 'Manage game';
  const picker = document.createElement('select');
  picker.id = 'catalog-game';
  label.htmlFor = picker.id;
  for (const game of games) {
    picker.add(new Option(game.title + (game.active ? ' · Open' : ' · Closed'), game.id));
  }
  if (games.some(game => game.id === selectedId)) picker.value = selectedId;
  const button = document.createElement('button');
  button.type = 'button';
  const selected = () => games[picker.selectedIndex];
  function updateButton() {
    const game = selected();
    button.textContent = (game.active ? 'Close ' : 'Open ') + game.title + ' to new matches';
  }
  picker.onchange = updateButton;
  updateButton();
  button.onclick = () => task(async () => {
    const game = selected();
    const result = await client.setCatalogActive(game.id, !game.active);
    if (!['retry','access-denied'].includes(result.status)) accepted(result);
    const current = (await loadCatalog(game.id))?.find(row => row.id === game.id);
    if (tables) await lobby?.refresh();
    if (result.status === 'access-denied') accepted(result);
    status.textContent = !current ? 'Refresh consoles to check catalog availability.' :
      current.active ? game.title + ' is open to new matches.' : game.title + ' is closed to new matches.';
    return byId('catalog-game');
  });
  catalog.append(label, picker, button);
  return games;
}

async function loadAlertPreferences() {
  const options = byId('alert-options');
  options.replaceChildren();
  const result = await client.alertPreferences();
  byId('retry-alerts').hidden = result.status !== 'retry';
  if (result.status === 'retry') {
    options.textContent = 'Notification preferences are unavailable.';
    return false;
  }
  const enabled = accepted(result);
  for (const [event, label] of Object.entries({
    invitation: 'Game invitation', your_turn: 'Your turn', message: 'Match message', game_over: 'Game over',
  })) {
    const group = document.createElement('fieldset');
    const legend = document.createElement('legend');
    legend.textContent = label;
    group.append(legend);
    for (const channel of ['email','sms']) {
      const wrapper = document.createElement('label');
      const box = document.createElement('input');
      box.type = 'checkbox';
      box.checked = enabled.some(p => p.event === event && p.channel === channel);
      box.onchange = () => task(async () => {
        const desired = box.checked;
        try {
          const result = await client.setAlertPreference(event, channel, desired);
          if (result.status === 'retry' || accepted(result) !== desired) {
            const loaded = await loadAlertPreferences();
            status.textContent = loaded ? label + ' preference reloaded from your account.' :
              'Could not confirm the change. Refresh notification preferences.';
            return;
          }
          status.textContent = label + ' preference saved.';
        } catch (error) {
          box.checked = !desired;
          throw error;
        }
      });
      wrapper.append(box, channel === 'sms' ? ' SMS' : ' Email');
      group.append(wrapper);
    }
    options.append(group);
  }
  return true;
}

async function loadProfile() {
  const result = await client.account();
  byId('unavailable-profile').hidden = result.status !== 'retry';
  if (result.status === 'retry') {
    profile.hidden = true;
    return false;
  }
  const data = accepted(result);
  registered = Boolean(data);
  for (const [name, key] of [['first','first_name'],['last','last_name'],['username','username']]) {
    profile.elements[name].value = data?.[key] ?? '';
    profile.elements[name].readOnly = registered;
  }
  profile.elements.preference.value = data?.display_preference ?? 'username';
  profile.hidden = false;
  return true;
}

credentials.onsubmit = event => {
  event.preventDefault();
  const signup = event.submitter?.value === 'signup';
  if (signup && config?.inviteOnly) return;
  task(async () => {
    const password = credentials.elements.password.value;
    credentials.elements.password.value = '';
    const data = await auth(signup ? 'signup' : 'token?grant_type=password', { email: credentials.elements.email.value, password });
    if (!data?.access_token || !data.user?.id) {
      status.textContent = signup ? 'Check your email for account confirmation, then sign in.' : 'Sign in again.';
      return;
    }
    await openAccount({ accountId:data.user.id, accessToken:data.access_token,
      refreshToken:data.refresh_token, email:data.user.email });
  });
};

async function openAccount(grant) {
    const restored = Boolean(grant.loginId);
    session = grant;
    byId('account-link').classList.add('signed-in');
    credentials.hidden = true;
    byId('member').hidden = false;
    profile.hidden = true;
    let first = false;
    if (config.inviteOnly) {
      byId('member').hidden = true;
      try {
        const label = accepted(await client.activateBeta());
        if (!label) throw Error('An invitation is required.');
        first = !accepted(await client.account());
        if (first) accepted(await client.register({firstName:'Beta',lastName:'Player',username:'BetaPlayer'}));
        registered = true;
        beta = betaPortal(client, task, accepted, () => !document.hidden && !onlinePage.hidden && byId('arena').hidden &&
          !document.querySelector('.online-tables .game-page:not([hidden])') &&
          !byId('beta-feedback').open && byId('beta-admin').hidden);
        byId('beta-account').hidden = false;
        byId('beta-identity').textContent = label;
        if (config.tables) tables = createTables(config, grant, remembered.fetch, () => busy);
        lobby = createLobby(client, () => busy, () => {
          signOut();
          status.textContent = 'Sign in again to check match updates.';
        }, tables);
        if (!restored) await remembered.save(grant).catch(() => false);
        byId('account-email').textContent = grant.email || 'Unavailable';
        byId('account-help').hidden = true;
        byId('member').hidden = false;
        showAccountView();
      } catch (error) {
        signOut(false);
        if (!restored) await auth('logout?scope=local', {}, grant.accessToken).catch(() => {});
        throw error;
      }
    } else {
      await loadProfile();
      await loadAlertPreferences();
    }
    await loadOwnerControls();
    await list();
    if (beta) {
      const target = location.hash;
      if (target === '#beta-feedback') {
        byId('beta-feedback').open = true;
        byId('beta-feedback').scrollIntoView();
      } else if (target === '#beta-admin') {
        if (!byId('owner-catalog').hidden) {
          await beta.refresh();
          byId('beta-admin').scrollIntoView();
        } else status.textContent = 'Administration is restricted to the site owner.';
      } else {
        let game = null;
        let activity = first ? 'account' : 'return_visit';
        try {
          const key = 'amuslate-visited/' + session.accountId;
          if (!first && !sessionStorage.getItem(key)) activity = 'welcome';
          sessionStorage.setItem(key,'yes');
          const local = sessionStorage.getItem('amuslate-local-return');
          if (!first && local && /^[a-zA-Z0-9_-]{1,100}$/.test(local)) {
            game = local;
            activity = 'after_game';
            sessionStorage.removeItem('amuslate-local-return');
            sessionStorage.removeItem('amuslate-browsed');
          } else if (!first && sessionStorage.getItem('amuslate-browsed')) {
            activity = 'browse';
            sessionStorage.removeItem('amuslate-browsed');
          }
        } catch {}
        if (!restored || game || activity === 'browse') await beta.ask(activity,game);
      }
    }
    if (beta && !grant.loginId) status.textContent += ' Browser storage unavailable. Sign-in lasts for this page only.';
}
byId('beta-feedback-form').onsubmit = event => {
  event.preventDefault();
  const form = event.currentTarget;
  task(async () => {
    const messageStatus = byId('beta-feedback-status');
    const { category, game, comment, followUp } = form.elements;
    const report = {
      category: category.value, game: game.value.trim() || null,
      comment: comment.value.trim(), followUp: followUp.checked,
    };
    if (!report.comment) {
      messageStatus.textContent = 'Enter a comment before sending feedback.';
      return;
    }
    const payload = JSON.stringify(report);
    if (pendingFeedback?.payload !== payload) pendingFeedback = { payload, id: crypto.randomUUID() };
    const receipt = await client.submitBetaFeedback(pendingFeedback.id, report);
    if (receipt.status === 'sign-in') {
      signOut();
      status.textContent = 'Sign in again to leave feedback.';
      return;
    }
    if (receipt.status === 'accepted' && receipt.data === pendingFeedback.id) {
      form.reset();
      pendingFeedback = null;
      messageStatus.textContent = 'Feedback sent. Thank you!';
    } else {
      messageStatus.textContent = 'Feedback was not confirmed. Try sending it again.';
    }
  });
};

async function loadBetaInbox(older = false) {
  const result = await client.listBetaFeedback(older ? feedbackCursor : null);
  if (result.status === 'access-denied') {
    byId('beta-inbox').hidden = true;
    byId('beta-inbox-items').replaceChildren();
    return;
  }
  if (older || !byId('beta-inbox').hidden) {
    if (result.status !== 'accepted') accepted(result);
  }
  if (result.status !== 'accepted') return;
  const list = byId('beta-inbox-items');
  if (!older) list.replaceChildren();
  for (const report of result.data) {
    const item = document.createElement('li');
    const title = document.createElement('strong');
    title.textContent = report.category + (report.game ? ' · ' + report.game : '');
    const detail = document.createElement('p');
    detail.textContent = report.comment;
    const date = new Date(report.submitted_at).toLocaleString();
    item.append(title, detail, date + (report.contact ? ' · Follow-up: ' + report.contact : ''));
    list.append(item);
  }
  feedbackCursor = result.data.at(-1)?.id ?? null;
  byId('beta-inbox-older').hidden = result.data.length < 25;
  byId('beta-inbox').hidden = false;
}

byId('beta-inbox-refresh').onclick = () => task(loadBetaInbox);
byId('beta-inbox-older').onclick = () => task(() => loadBetaInbox(true));
byId('quick-replies').onclick = event => {
  if (!event.target.matches('button')) return;
  const input = byId('send-message').elements.body;
  input.value = event.target.textContent;
  input.focus();
};
byId('send-message').onsubmit = event => {
  event.preventDefault();
  const input = event.currentTarget.elements.body;
  task(async () => {
    const body = input.value.trim();
    if (!body) throw new Error('Enter a message.');
    // PostgreSQL char_length counts Unicode code points. HTML maxlength counts UTF-16 units.
    if ([...body].length > 240) throw new Error('Use 240 characters or fewer.');
    if (!pendingMessage || pendingMessage.body !== body || pendingMessage.matchId !== match.match_id) {
      const id = messageReceipt(match.match_id) ?? crypto.randomUUID();
      pendingMessage = { id, matchId: match.match_id, body };
      messageReceipt(match.match_id, id);
    }
    const result = await client.sendMessage(match.match_id, pendingMessage.id, body);
    if (['rejected','access-denied'].includes(result.status)) {
      messageReceipt(match.match_id, null);
      pendingMessage = null;
    }
    if (result.status === 'rejected' && result.code === '55000') {
      await reconnect(match.match_id);
      status.textContent = 'Message not sent. This match is closed to new messages.';
      return;
    }
    const ack = await acceptedSeatResult(result);
    if (ack !== pendingMessage.id) throw new Error('Could not confirm the message.');
    messageReceipt(match.match_id, null);
    pendingMessage = null;
    input.value = '';
    await reconnect(match.match_id);
  });
};
byId('invite-form').onsubmit = event => {
  event.preventDefault();
  const form = event.currentTarget;
  if (beta && (form.elements.game.disabled ||
      form.elements.player.disabled || !form.elements.player.value)) return;
  if (tables && !tables.unified()) {
    status.textContent = 'Refresh matches to reconnect before inviting a player.';
    return;
  }
  if (tables?.unified()) {
    void tables?.invite(form.elements.game.value, form.elements.player.value);
    return;
  }
  sendInvitation(beta ? form.elements.player.value : form.elements.opponent.value.trim(), false);
};
function sendInvitation(name, bot) {
  task(async () => {
    const opponent = accepted(await client.findUsername(name));
    if (beta && opponent && Boolean(opponent.is_ai) !== bot) throw new Error('Refresh matches and choose a player again.');
    if (beta && opponent?.is_ai && !confirm('Play Connect Four with Beta Test Bot, an AI-controlled player?')) return;
    if (!opponent) throw new Error(beta ? 'No activated player found with that beta name.' : 'No player found with that username.');
    // Keep an ambiguous invitation bound to the same recipient and action across reloads.
    const key = 'amuslate-invite/' + session.accountId + '/' + opponent.account_id;
    const actionId = sessionStorage.getItem(key) ?? crypto.randomUUID();
    sessionStorage.setItem(key, actionId);
    const result = await client.invite(opponent.account_id, actionId);
    if (['rejected','access-denied'].includes(result.status)) sessionStorage.removeItem(key);
    const receipt = accepted(result);
    if (receipt.action_id !== actionId || !receipt.match_id) throw new Error('Invite acknowledgement missing. Retry the same opponent.');
    sessionStorage.removeItem(key);
    const fields = byId('invite-form').elements;
    fields.player.value = fields.opponent.value = '';
    await list();
    if (beta) {
      status.textContent = opponent.is_ai ? 'Beta Test Bot is AI controlled. Refresh in 30 seconds to start.' : 'Invitation sent.';
      await beta.ask('invite');
    }
  });
};
profile.onsubmit = event => {
  event.preventDefault();
  task(async () => {
    const values = Object.fromEntries(new FormData(profile));
    const result = registered ? await client.setDisplayPreference(values.preference) :
      await client.register({ firstName: values.first, lastName: values.last, username: values.username, preference: values.preference });
    if (result.status !== 'retry') accepted(result);
    const loaded = await loadProfile();
    status.textContent = !loaded ? 'Refresh your player profile to check the saved settings.' :
      result.status === 'retry' ? 'Player profile reloaded. Review your saved settings.' : 'Profile saved.';
  });
};
async function logoutAccount() {
  const current = session || await remembered?.read().catch(() => null);
  if (!current) return;
  const token = current.accessToken;
  await remembered?.clear(current);
  signOut(false);
  const signedOut = remembered ? 'Signed out of Amuslate on this browser.' : 'Signed out of this page.';
  status.textContent = signedOut;
  try {
    await auth('logout?scope=local', {}, token);
  } catch {
    status.textContent = signedOut + ' The account service could not confirm sign-out.';
  }
}
byId('logout').onclick = () => task(logoutAccount);

export async function endBetaSession() {
  if (busy) {
    status.textContent = 'Wait for the current action to finish, then sign out again.';
    return false;
  }
  let complete = false;
  await task(async () => { await logoutAccount(); complete = true; });
  return complete;
}
async function leaveMatch(kind) {
  const { match_id: id, version } = match;
  const question = kind === 'quit' ? 'Leave this match and give up your seat?' : 'End this match for both players?';
  if (!window.confirm(question)) return;
  await acceptedMatchCommand(id, await client.submit({ matchId: id, expectedVersion: version, kind }));
  previousMatch(null);
  await list();
  status.textContent = kind === 'quit' ? 'You left the match.' : 'Match ended for everyone.';
}
byId('quit-match').onclick = () => task(() => leaveMatch('quit'));
byId('end-match').onclick = () => task(() => leaveMatch('cancel'));
byId('resume').onclick = () => task(async () => { await reconnect(previousMatch()); resumed = true; }, true);
byId('back-to-matches').onclick = () => task(async () => {
  const activity = match?.status === 'completed' ? 'after_game' : resumed ? 'resume' : null;
  resumed = false;
  await list();
  if (activity) await beta?.ask(activity,'connect_four');
  return byId('refresh');
});
byId('beta-bot').onclick = () => {
  if (tables && !tables.unified()) {
    status.textContent = 'Refresh matches to reconnect before starting a bot game.';
    return;
  }
  if (tables?.unified()) return tables.invite(byId('invite-form').elements.game.value, 'Beta Test Bot');
  if (beta) sendInvitation('Beta Test Bot', true);
};
byId('pair-form').onsubmit = event => {
  event.preventDefault();
  const form = event.currentTarget;
  task(async () => {
    const claim = {
      hardwareUid: form.elements.uid.value.trim(),
      displayCode: form.elements.code.value.trim(),
      friendlyName: form.elements.nickname.value.trim() || null,
    };
    let result = await client.confirmDevicePairing(claim);
    // The server returns the original receipt for the same owner and pairing attempt.
    if (result.status === 'retry') result = await client.confirmDevicePairing(claim);
    if (result.status === 'retry') throw new Error('Pairing is unconfirmed. Try the same console ID and code again.');
    if (result.status === 'invalid-request') throw new Error('Check the console ID and the 16-digit hexadecimal pairing code.');
    if (accepted(result)?.state !== 'paired') throw new Error('Could not confirm pairing. Refresh your consoles.');
    form.reset();
    byId('pair-console').open = false;
    await loadOwnerControls();
    status.textContent = 'Console paired.';
  });
};
byId('retry-profile').onclick = () => task(async () => {
  status.textContent = await loadProfile() ? 'Player profile reloaded.' : 'Profile settings are still unavailable.';
});
byId('retry-alerts').onclick = () => task(async () => {
  status.textContent = await loadAlertPreferences() ? 'Notification preferences reloaded from your account.' :
    'Notification preferences are still unavailable.';
});
byId('refresh-devices').onclick = () => task(loadOwnerControls);
byId('older-lobbies').onclick = () => task(appendLobbyPage);
byId('older-matches').onclick = () => task(appendMatchPage);
byId('refresh').onclick = () => task(list);

try {
  config = await (await fetch('assets/preview-services.json', { cache: 'no-store' })).json();
  if (config && new URL(config.origin).origin === config.origin && config.origin.startsWith('https://') &&
      /^sb_publishable_[A-Za-z0-9_-]+$/.test(config.key)) {
    if (config.inviteOnly) remembered = browserSession(config, () => session, () => {
      signOut(false);
      location.reload();
    });
    client = new AmuslateOnlineClient({ projectOrigin: config.origin, publishableKey: config.key,
      getSession: () => session, fetch: remembered?.fetch ?? fetchWithSession, outbox: await IndexedDbMatchOutbox.open() });
    credentials.querySelector('[value="signup"]').hidden = Boolean(config.inviteOnly);
    byId('beta-feedback').hidden = !config.inviteOnly;
    if (config.inviteOnly) {
      document.body.classList.add('beta-online');
      const resetDialog=byId('reset-dialog'), resetForm=byId('reset-form');
      const requestReset=resetForm.querySelector('.primary');
      byId('forgot-password').hidden=false;
      byId('forgot-password').onclick=()=>{
        resetForm.elements.email.value=credentials.elements.email.value;
        requestReset.hidden=false;
        byId('reset-status').textContent='';
        resetDialog.showModal();
      };
      byId('reset-close').onclick=()=>resetDialog.close();
      resetForm.onsubmit=async event=>{
        event.preventDefault();
        if(requestReset.disabled) return;
        requestReset.disabled=true;
        const message=byId('reset-status');
        message.textContent='Requesting help…';
        try {
          const result=await fetch(config.origin+'/functions/v1/beta-access',{
            method:'POST',credentials:'omit',redirect:'error',signal:AbortSignal.timeout(12000),
            headers:{apikey:config.key,'Content-Type':'application/json'},
            body:JSON.stringify({action:'request',email:resetForm.elements.email.value.trim()})
          });
          if(result.status!==202) throw Error();
          requestReset.hidden=true;
          message.textContent='If you have a tester account, check your inbox and spam folder for a link from accounts@beta.amuslate.com. Wait five minutes before trying again. If it never arrives, reply to your invitation.';
        } catch { message.textContent='Could not confirm your request. Try again or reply to your invitation.'; }
        finally { requestReset.disabled=false; }
      };
      installNavigation();
      byId('matches-link').href = '#online';
      byId('account-link').href = '#account';
      showAccountView();
      window.addEventListener('hashchange', () => {
        showAccountView();
        if (['#online','#account'].includes(location.hash)) window.scrollTo(0,0);
      });
      const admin = document.querySelector('.admin-nav');
      admin.addEventListener('click', () => {
        if (admin.hidden) return;
        history.pushState(null, '', onlinePage.dataset.adminPath);
        window.dispatchEvent(new PopStateEvent('popstate'));
      });
      byId('account-dashboard').onclick = () => {
        if (!admin.hidden) admin.click();
      };
      if ('BroadcastChannel' in window) {
        const channel = new BroadcastChannel('amuslate-beta-exit');
        channel.onmessage = event => {
          if (event.data !== 'sign-out') return;
          if (busy) {
            signOut(false);
            location.reload();
          } else void endBetaSession();
        };
      }
      byId('beta-bot').hidden = false;
      byId('alert-heading').parentElement.hidden = true;
      byId('username-field').hidden = true;
      byId('invite-form').elements.opponent.disabled = true;
      byId('player-field').hidden = byId('game-field').hidden = false;
      const send = byId('invite-form').querySelector('button');
      send.textContent = 'Send invitation';
      send.disabled = true;
      byId('review-updates').onclick = () => {
        location.hash = 'online';
        showAccountView();
        task(async () => {
          await list();
          byId('online-games').scrollIntoView();
          return byId('refresh');
        });
      };
      byId('quick-replies').lastElementChild.hidden = true;
      byId('send-message').elements.body.readOnly = true;
      byId('message-limit').textContent = 'Choose a quick reply to keep your identity private.';
    }
    const grant = await remembered?.read().catch(() => null);
    if (grant) {
      status.textContent = 'Restoring your account…';
      await task(() => openAccount(grant));
    } else {
      credentials.hidden = false;
      status.textContent = config.inviteOnly ? 'Sign in with your invited beta account.' : 'Sign in to open your matches.';
    }
  } else {
    status.textContent = 'Account services are offline in this preview. Local games are available.';
  }
} catch {
  status.textContent = 'Account services are unavailable. Local games are available.';
}

// Revalidate after a game or a cached history traversal, including sign-out
// in another tab while this document was frozen.
window.addEventListener('pageshow', event => {
  if (event.persisted && config?.inviteOnly) location.reload();
});

// Normal navigation keeps the open board and its poller in one document.
function installNavigation() {
  const routes = new Map();
  const matches = location.pathname;
  onlinePage.dataset.adminPath = matches + '#beta-admin';
  const main = byId('main');
  for (const template of main.querySelectorAll('template[data-route]')) {
    const file = template.dataset.route;
    const path = new URL(file === 'index.html' ? './' : file, location.href).pathname;
    routes.set(path, { template, file });
  }
  function render() {
    const route = routes.get(location.pathname);
    for (const entry of routes.values()) if (entry.view) entry.view.hidden = entry !== route;
    onlinePage.hidden = Boolean(route);
    document.body.classList.toggle('beta-online', !route);
    document.querySelectorAll('.masthead [aria-current]').forEach(link => link.removeAttribute('aria-current'));
    if (route) {
      document.body.classList.remove('account-view','admin-view','matches-view');
      if (!route.view) {
        route.view = document.createElement('div');
        route.view.append(route.template.content.cloneNode(true));
        main.append(route.view);
        if (route.file === 'player.html') {
          import('./library.mjs').catch(() => { /* Unfiltered games are still playable. */ });
        }
      }
      if (route.file === 'player.html') {
        try { sessionStorage.setItem('amuslate-browsed','yes'); } catch {}
      }
      document.title = route.template.dataset.title + ' | Amuslate';
      const href = route.file === 'index.html' ? './' : route.file;
      document.querySelector('.masthead a[href="' + href + '"]')?.setAttribute('aria-current','page');
    } else {
      showAccountView();
    }
    main.focus({preventScroll:true});
    window.scrollTo(0,0);
    if (!busy) void lobby?.refresh();
  }
  document.addEventListener('click', event => {
    if (!lobby || event.defaultPrevented || event.button || event.ctrlKey || event.metaKey ||
        event.shiftKey || event.altKey) return;
    const link = event.target.closest('a[href]');
    if (!link || link.target || link.hasAttribute('download')) return;
    const url = new URL(link.href);
    if (url.origin !== location.origin || url.search) return;
    const href = link.getAttribute('href');
    const destination = routes.has(url.pathname) && !url.hash ? url.pathname :
      ['#online','#account','#beta-admin','matches.html','matches.html#beta-feedback','matches.html#online'].includes(href)
        ? matches + (url.hash || '#online') : null;
    if (!destination) return;
    event.preventDefault();
    if (destination !== location.pathname + location.hash) history.pushState(null,'',destination);
    render();
    if (url.hash === '#beta-feedback') {
      byId('beta-feedback').open = true;
      byId('beta-feedback').scrollIntoView();
      byId('beta-feedback').querySelector('select').focus();
    }
  },true);
  window.addEventListener('popstate', () => {
    if (!byId('arena').hidden && location.hash !== '#play-connect_four') clearMatch();
    if (!lobby && (onlinePage.hidden || routes.has(location.pathname))) location.reload();
    else render();
  });
}
