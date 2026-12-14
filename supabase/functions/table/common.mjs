export function check(ok) {
  if (!ok) throw Error("Invalid command");
}
export const range = (n) => Array.from({ length: n }, (_, i) => i);
export const sum = (a) => a.reduce((x, y) => x + y, 0);
export function random(n) {
  let x;
  do {
    x = crypto.getRandomValues(new Uint32Array(1))[0];
  } while (x >= 2 ** 32 - (2 ** 32 % n));
  return x % n;
}
export const die = () => random(6) + 1;
export function shuffle(a) {
  for (let i = a.length - 1; i > 0; i--) {
    let j = random(i + 1);
    [a[i], a[j]] = [a[j], a[i]];
  }
  return a;
}
export function remove(a, x) {
  const i = a.indexOf(x);
  check(i >= 0);
  a.splice(i, 1);
}
export function result(s, a, b) {
  s.winner = a === b ? -1 : +(b > a);
}
export function counts(a) {
  let m = new Map();
  for (let x of a) m.set(x, (m.get(x) || 0) + 1);
  return m;
}
