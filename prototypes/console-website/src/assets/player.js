import { comparisonName, EMPTY_BOARD, matchStatus, playCell, tableNames } from './practice-rules.js';

const libraryFilters = document.querySelector('.library-filters');
const libraryCategories = document.querySelectorAll('[data-game-category]');

libraryFilters.addEventListener('click', (event) => {
  const selected = event.target.closest('[data-game-filter]');
  if (!selected) return;

  const category = selected.dataset.gameFilter;
  for (const button of libraryFilters.querySelectorAll('[data-game-filter]')) {
    button.setAttribute('aria-pressed', String(button === selected));
  }
  for (const group of libraryCategories) {
    group.hidden = category !== 'all' && group.dataset.gameCategory !== category;
    if (!group.hidden) group.open = true;
  }
});
libraryFilters.hidden = false;

const table = document.querySelector('#practice-table');
const form = document.querySelector('#profile-form');
const cells = Array.from(document.querySelectorAll('[data-cell]'));
const nameX = document.querySelector('#player-x-name');
const nameO = document.querySelector('#player-o-name');
const gameStatus = document.querySelector('#game-status');
const profileStatus = document.querySelector('#profile-status');
const reset = document.querySelector('#new-round');
const positions = [
  'Top left', 'Top center', 'Top right',
  'Middle left', 'Center', 'Middle right',
  'Bottom left', 'Bottom center', 'Bottom right',
];

let board = EMPTY_BOARD;
let names = readTableNames();

function readTableNames() {
  const values = new FormData(form);

  return tableNames(['x', 'o'].map((seat) => ({
    first: values.get(`${seat}-first`).trim(),
    last: values.get(`${seat}-last`).trim(),
    username: values.get(`${seat}-username`).trim(),
    display: values.get(`${seat}-display`),
  })));
}

function renderTable() {
  [nameX.textContent, nameO.textContent] = names;
  const { winner, line, draw, turn } = matchStatus(board);
  const playerLabel = (mark) => `${names[mark === 'X' ? 0 : 1]} (${mark})`;

  if (winner) {
    gameStatus.textContent = `${playerLabel(winner)} wins!`;
  } else if (draw) {
    gameStatus.textContent = 'Draw. The board is full.';
  } else {
    gameStatus.textContent = `${playerLabel(turn)} to play.`;
  }

  cells.forEach((cell, index) => {
    const mark = board[index];
    const empty = mark === '-';
    cell.classList.toggle('cross', mark === 'X');
    cell.classList.toggle('ring', mark === 'O');
    cell.classList.toggle('winning-cell', line?.includes(index) ?? false);
    cell.setAttribute('aria-label', `${positions[index]}, ${empty ? 'empty' : mark}`);
    cell.setAttribute('aria-disabled', String(!empty || !turn));
  });
}

cells.forEach((cell, index) => {
  cell.addEventListener('click', () => {
    const nextBoard = playCell(board, index);
    if (nextBoard === board) return;
    board = nextBoard;
    renderTable();
  });
});

reset.addEventListener('click', () => {
  board = EMPTY_BOARD;
  renderTable();
  cells[0].focus();
});

form.addEventListener('input', () => {
  for (const input of form.querySelectorAll('input')) {
    input.setCustomValidity('');
  }
  profileStatus.textContent = '';
});

form.addEventListener('submit', (event) => {
  event.preventDefault();
  for (const input of form.querySelectorAll('input')) {
    if (!input.value.trim()) input.setCustomValidity('Enter a value.');
  }

  const xUsername = form.elements.namedItem('x-username');
  const oUsername = form.elements.namedItem('o-username');
  if (oUsername.value.trim() && comparisonName(xUsername.value) === comparisonName(oUsername.value)) {
    oUsername.setCustomValidity('Choose a different username for Player O.');
  }

  if (!form.reportValidity()) return;
  names = readTableNames();
  renderTable();
  profileStatus.textContent = `Player X is ${names[0]}. Player O is ${names[1]}.`;
});

renderTable();
table.hidden = false;
