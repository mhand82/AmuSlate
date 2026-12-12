import { cp, mkdir, readFile, writeFile } from 'node:fs/promises';

const source = new URL('./src/', import.meta.url);
const output = new URL('./dist/', import.meta.url);
const read = (path) => readFile(new URL(path, source), 'utf8');
const layout = await read('layout.html');
const projectUrl = process.env.AMUSLATE_SUPABASE_URL ?? '';
const publishableKey = process.env.AMUSLATE_SUPABASE_PUBLISHABLE_KEY ?? '';
const stagingPasswordAuth = process.env.AMUSLATE_STAGING_PASSWORD_AUTH === '1';
if ((projectUrl || publishableKey) &&
    (!/^https:\/\/[a-z0-9-]+\.supabase\.co$/.test(projectUrl) ||
     !/^sb_publishable_[\w-]+$/.test(publishableKey))) {
  throw new Error('Set a Supabase project URL and a publishable key for the online preview.');
}
const pages = [
  { file: 'index.html', title: 'Make room for play', description: 'Meet Amuslate, a portable E-ink tabletop game console, and explore its browser companion.' },
  { file: 'player.html', title: 'Player preview', description: 'Play a local game of Tic-tac-toe and try the Amuslate player name settings.' },
  { file: 'admin.html', title: 'Admin preview', description: 'Explore the planned Amuslate administration workspace.' },
];

await mkdir(output, { recursive: true });
for (const page of pages) {
  const content = await read(`pages/${page.file}`);
  const html = layout.replace(/\{\{(\w+)\}\}/g, (_, key) => {
    if (key === 'content') return content;
    if (key === 'playerCurrent') return page.file === 'player.html' ? ' aria-current="page"' : '';
    if (key === 'adminCurrent') return page.file === 'admin.html' ? ' aria-current="page"' : '';
    return page[key];
  });
  await writeFile(new URL(page.file, output), html);
}
await cp(new URL('assets/', source), new URL('assets/', output), { recursive: true });
await writeFile(new URL('assets/online-config.js', output),
  `export default ${JSON.stringify({ projectUrl, publishableKey, stagingPasswordAuth })};\n`);
console.log(`Built ${pages.length} pages in web-portal/dist.`);
