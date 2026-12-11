const library = document.querySelector('#library');
const launcher = document.querySelector('#library-launcher');
const groups = [...library.querySelectorAll('details')];
const shelf = launcher.querySelector('.console-shelf');
const filters = launcher.querySelector('.library-filters');
const previous = document.querySelector('#library-prev');
const next = document.querySelector('#library-next');
const pageSize = 6;
const games = [];
const categories = groups.map(group => group.querySelector('summary').textContent.trim());
const filterNames = ['All games', 'Favorites', ...categories];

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
let page = Number.isSafeInteger(view?.page) ? view.page : 0;

for (const [index, group] of groups.entries()) {
  for (const item of group.querySelectorAll('li')) {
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
    games.push({ item, path, star, category: categories[index] });
    shelf.append(item);
  }
  group.remove();
}

for (const name of filterNames) {
  const button = document.createElement('button');
  button.textContent = name;
  button.type = 'button';
  button.onclick = () => { selected = name; page = 0; render(); };
  filters.append(button);
}

function render() {
  const matching = games.filter(game => selected === 'All games' || selected === game.category ||
    (selected === 'Favorites' && favorites.has(game.path)));
  const pages = Math.ceil(matching.length / pageSize);
  page = Math.max(0, Math.min(page, pages - 1));
  const visible = new Set(matching.slice(page * pageSize, (page + 1) * pageSize));
  for (const game of games) {
    game.item.hidden = !visible.has(game);
    const favorite = favorites.has(game.path);
    game.star.setAttribute('aria-pressed', String(favorite));
    game.star.textContent = favorite ? '★' : '☆';
  }
  for (const filter of filters.children) filter.setAttribute('aria-pressed', String(filter.textContent === selected));
  previous.disabled = page === 0;
  next.disabled = page + 1 >= pages;
  document.querySelector('#library-count').textContent = pages ? 'Page ' + (page + 1) + ' of ' + pages : 'No favorites yet';
  launcher.querySelector('.empty-shelf').hidden = matching.length > 0;
  write('sessionStorage', 'amuslate-library-view', { filter: selected, page });
}

previous.onclick = () => { page--; render(); if (previous.disabled && !next.disabled) next.focus(); };
next.onclick = () => { page++; render(); if (next.disabled && !previous.disabled) previous.focus(); };
render();
launcher.hidden = false;
