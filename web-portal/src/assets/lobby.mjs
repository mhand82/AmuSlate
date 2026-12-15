// Keep the directory and notices in the signed-in document only.
const byId = id => document.getElementById(id);
const labels = {
  invitation: 'New invitation from',
  accepted: 'Invitation accepted by',
  start: 'Your first move against',
  started: 'Game started by',
  move: 'New move by',
  finished: 'Game finished with',
};
const namePattern = /^(?:Beta User [1-9]\d*|Amuslate Admin)$/;

export function createLobby(client, isBusy, onExpired, tables) {
  const form = byId('invite-form');
  const picker = form.elements.player;
  const game = form.elements.game;
  const send = form.querySelector('button');
  const status = byId('picker-status');
  const count = byId('match-count');
  const panel = byId('match-updates');
  const list = byId('update-list');
  const identity = byId('beta-identity').textContent;
  let alive = true, serial = 0, signature = '', roster = '', pending = false;
  const seen = new Set();

  function display(rows) {
    const current = rows.filter(row => row.game_id === 'connect_four' &&
      Object.hasOwn(labels,row.kind) && !seen.has(row.match_id + '/' + row.version));
    const key = JSON.stringify(current);
    if (key === signature) return;
    signature = key;
    count.hidden = panel.hidden = current.length === 0;
    count.textContent = current.length ? String(current.length) : '';
    count.title = current.length + ' match updates';
    list.replaceChildren(...current.map(row => {
      const item = document.createElement('li');
      const opponent = namePattern.test(row.opponent) || row.opponent === 'Beta Test Bot'
        ? row.opponent : 'another player';
      item.textContent = 'Connect Four · ' + labels[row.kind] + ' ' + opponent +
        (row.kind === 'accepted' ? ' · Ready to start' : row.kind === 'move' ? ' · Your turn' : '');
      return item;
    }));
  }

  function resetPicker(message) {
    roster = '';
    picker.replaceChildren(new Option('Choose a player',''));
    picker.disabled = game.disabled = send.disabled = true;
    status.textContent = message;
  }
  async function refresh() {
    const request = ++serial;
    pending = true;
    const result = await client.betaLobby();
    if (!alive || request !== serial) return;
    pending = false;
    if (result.status === 'sign-in') { onExpired(); return; }
    const data = result.data;
    if (result.status !== 'accepted' || !Array.isArray(data?.players) ||
        !Array.isArray(data.games) || !Array.isArray(data.updates)) {
      resetPicker('Player list and updates unavailable. Try Refresh matches.');
      display([]);
      return;
    }
    const players = data.players.filter(name => name !== identity && namePattern.test(name));
    if (JSON.stringify(players) !== roster) {
      roster = JSON.stringify(players);
      const prior = picker.value;
      picker.replaceChildren(new Option('Choose a player',''), ...players.map(name => new Option(name,name)));
      if (players.includes(prior)) picker.value = prior;
    }
    picker.disabled = !players.length;
    const available = await tables?.refresh(data.updates);
    if (!alive || request !== serial) return;
    if (!tables?.unified()) game.options[0].disabled = !data.games.includes('connect_four');
    if (game.selectedOptions[0]?.disabled && available)
      game.selectedIndex = [...game.options].findIndex(option => !option.disabled);
    game.disabled = tables?.unified() ? !tables.available() : game.options[0].disabled && !available;
    byId('beta-bot').disabled = game.disabled;
    send.disabled = picker.disabled || game.disabled;
    const message = game.disabled ? 'Online invitations are currently unavailable.' :
      available && players.length ? 'Choose a player and game.' :
      players.length ? 'Connect Four is the first game available online.' :
        'No other players have activated their accounts yet. Check again with Refresh matches.';
    if (status.textContent !== message) status.textContent = message;
    display(data.updates);
  }
  function poll() {
    if (alive && (!document.hidden || tables?.allowBackgroundAlerts()) && !pending && !isBusy()) void refresh();
  }
  const timer = setInterval(poll, 20000);
  document.addEventListener('visibilitychange',poll);
  status.hidden = false;
  resetPicker('Checking available players…');
  return {
    refresh,
    viewed(snapshot) {
      seen.add(snapshot.match_id + '/' + snapshot.version);
      void refresh();
    },
    stop() {
      alive = false;
      clearInterval(timer);
      document.removeEventListener('visibilitychange',poll);
      resetPicker('');
      display([]);
      status.hidden = true;
    },
  };
}
