const launcher = document.querySelector('#library-launcher');
const groups = [...launcher.querySelectorAll('.library-group')].map(section => ({
  section, name: section.querySelector('h2').textContent.trim(), games: [],
}));
const filters = launcher.querySelector('.library-filters');
const filterNames = ['All games', 'Favorites', ...groups.map(group => group.name)];

function read(storage, key, fallback) {
  try { return JSON.parse(window[storage].getItem(key)) ?? fallback; }
  catch { return fallback; }
}
function write(storage, key, value) {
  try { window[storage].setItem(key, JSON.stringify(value)); }
  catch { /* The launcher also works in memory when storage is unavailable. */ }
}

const cached = read('localStorage', 'amuslate-library-favorites', []);
const favorites = new Set(Array.isArray(cached) ? cached.filter(value => typeof value === 'string') : []);
const view = read('sessionStorage', 'amuslate-library-view', {});
let selected = filterNames.includes(view?.filter) ? view.filter : 'All games';


for (const group of groups) {
  for (const item of group.section.querySelectorAll('li')) {
    const link = item.querySelector('a');
    const path = link.getAttribute('href');
    const name = link.textContent.trim();
    const star = document.createElement('button');
    star.type = 'button';
    star.className = 'favorite-game';
    star.setAttribute('aria-label', name + ' favorite on this browser');
    star.onclick = () => {
      if (favorites.has(path)) favorites.delete(path);
      else favorites.add(path);
      write('localStorage', 'amuslate-library-favorites', [...favorites]);
      render();
      if (item.hidden) filters.querySelector('[aria-pressed="true"]').focus();
    };
    item.append(star);
    group.games.push({ item, path, star });
  }
}

for (const name of filterNames) {
  const button = document.createElement('button');
  button.textContent = name;
  button.type = 'button';
  button.onclick = () => { selected = name; render(); };
  filters.append(button);
}

function render() {
  const favoritesOnly = selected === 'Favorites';
  for (const { section, name, games } of groups) {
    let hasGames = false;
    for (const { item, path, star } of games) {
      const favorite = favorites.has(path);
      item.hidden = favoritesOnly && !favorite;
      if (!item.hidden) hasGames = true;
      star.setAttribute('aria-pressed', String(favorite));
      star.textContent = favorite ? '★' : '☆';
    }
    section.hidden = favoritesOnly ? !hasGames : selected !== 'All games' && selected !== name;
  }
  for (const filter of filters.children) filter.setAttribute('aria-pressed', String(filter.textContent === selected));
  launcher.querySelector('.empty-shelf').hidden = !favoritesOnly || groups.some(group => !group.section.hidden);
  write('sessionStorage', 'amuslate-library-view', { filter: selected });
}

render();
filters.hidden = false;
import('./resume.mjs').then(m=>m.showSaves(launcher)).catch(()=>{});
