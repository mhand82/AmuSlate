export const EMPTY_BOARD = '---------';

const WINNING_LINES = [
  [0, 1, 2], [3, 4, 5], [6, 7, 8],
  [0, 3, 6], [1, 4, 7], [2, 5, 8],
  [0, 4, 8], [2, 4, 6],
];

export function comparisonName(name) {
  return name.trim().normalize('NFC').toLowerCase();
}

export function tableNames(profiles) {
  const firstNameCounts = new Map();
  for (const profile of profiles) {
    if (profile.display === 'first') {
      const key = comparisonName(profile.first);
      firstNameCounts.set(key, (firstNameCounts.get(key) ?? 0) + 1);
    }
  }

  return profiles.map(({ first, last, username, display }) => {
    if (display === 'username') return username;
    if (firstNameCounts.get(comparisonName(first)) > 1) return `${first} ${last}`;
    return first;
  });
}

export function winningLine(board) {
  return WINNING_LINES.find(([first, second, third]) =>
    board[first] !== '-' && board[first] === board[second] && board[first] === board[third]
  );
}

export function matchStatus(board) {
  const line = winningLine(board);
  if (line) return { winner: board[line[0]], line };
  if (!board.includes('-')) return { draw: true };

  const xCount = board.split('X').length - 1;
  const oCount = board.split('O').length - 1;
  return { turn: xCount === oCount ? 'X' : 'O' };
}

export function playCell(board, index) {
  const { turn } = matchStatus(board);
  if (!turn || board[index] !== '-') return board;
  return board.slice(0, index) + turn + board.slice(index + 1);
}
