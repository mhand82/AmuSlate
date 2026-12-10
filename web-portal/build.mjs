import { cp, mkdir, readFile, writeFile } from 'node:fs/promises';

const source = new URL('./src/', import.meta.url);
const output = new URL('./dist/', import.meta.url);
const read = (path) => readFile(new URL(path, source), 'utf8');
const layout = await read('layout.html');
const pages = [
  { file: 'index.html', title: 'Make room for play', description: 'Meet the Amuslate E-ink tabletop console, or play Tic-tac-toe with a friend in your browser.' },
  { file: 'player.html', title: 'Play Tic-tac-toe', description: 'Play two-player Tic-tac-toe on one screen and choose the names shown at the table.' },
  { file: 'getting-started.html', title: 'Getting started', description: 'Learn how to start a two-player game of Tic-tac-toe and change the names at your table.' },
  { file: 'support.html', title: 'Support', description: 'Find answers to common Amuslate questions and report a problem.' },
  { file: 'admin.html', title: 'Admin preview', description: 'Explore the planned Amuslate administration workspace.' },
];

await mkdir(output, { recursive: true });
for (const page of pages) {
  const current = (file) => page.file === file ? ' aria-current="page"' : '';
  const fields = {
    ...page,
    content: await read(`pages/${page.file}`),
    robots: page.file === 'admin.html' ? '  <meta name="robots" content="noindex, nofollow">\n' : '',
    homeCurrent: current('index.html'),
    playerCurrent: current('player.html'),
    startCurrent: current('getting-started.html'),
    supportCurrent: current('support.html'),
  };
  const html = layout.replace(/\{\{(\w+)\}\}/g, (_, key) => fields[key]);
  await writeFile(new URL(page.file, output), html);
}
await cp(new URL('assets/', source), new URL('assets/', output), { recursive: true });
console.log(`Built ${pages.length} pages in web-portal/dist.`);
