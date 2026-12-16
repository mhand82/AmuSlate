import { gameDisplay } from './game-display.mjs';
import { cp, mkdtemp, readFile, rename, rm, writeFile } from 'node:fs/promises';

import { fileURLToPath, pathToFileURL } from 'node:url';
import { adaptGameHaptics } from './game-haptics-build.mjs';

const source = new URL('./src/', import.meta.url);
const output = new URL('./dist/', import.meta.url);
const read = (path) => readFile(new URL(path, source), 'utf8');
const inviteOnly = process.env.AMUSLATE_PREVIEW_INVITE_ONLY === '1';
const pages = [
  { file: 'index.html', title: 'Game Night Everyday', description: 'Explore 31 games and play online with friends and family, one turn at a time.' },
  { file: 'about.html', title: 'About Amuslate', description: 'Meet the upcoming Amuslate E-ink console for tabletop games with friends and family.' },
  { file: 'player.html', title: 'Game library', description: 'Browse and play the 31 local Amuslate games.' },
  { file: 'matches.html', title: 'Online matches', description: 'Open a shared Amuslate match and manage your player profile.' },
  { file: 'admin.html', title: 'Catalog administration', description: 'Open the Amuslate site owner’s catalog controls.' },
  { file: 'beta-invite.html', title: 'Accept a beta invitation', description: 'Set up your Amuslate beta account.' },
];

// A failed or misconfigured build must never leave a previous beta artifact
// available for accidental upload. dist is generated, never an original export.
await rm(output, { recursive: true, force: true });

// Only public client configuration belongs in the static artifact.
const origin = process.env.AMUSLATE_PREVIEW_AUTH_ORIGIN;
const key = process.env.AMUSLATE_PREVIEW_PUBLISHABLE_KEY;
let services = null;
if (inviteOnly && (!origin || !key)) throw new Error('The invite-only build needs an isolated account service');
if (origin || key) {
  const url = new URL(origin);
  if (url.protocol !== 'https:' || url.origin !== origin || !/^sb_publishable_[A-Za-z0-9_-]+$/.test(key ?? '')) {
    throw new Error('Expected a bare HTTPS origin and a publishable preview key');
  }
  services = { origin, key, ...(inviteOnly && { inviteOnly, ...(process.env.AMUSLATE_PREVIEW_TABLES === '1' && { tables: true }) }) };
}

// Stage beside dist so that a successful rename publishes the complete build.
const stagingPath = await mkdtemp(fileURLToPath(new URL('./.build-', import.meta.url)));
const staging = pathToFileURL(stagingPath + '/');
try {
  const layout = await read('layout.html');
  for (const page of pages) {
    let content = await read(`pages/${page.file}`);
    // Use the same page sources for navigation inside an in-memory sign-in.
    if (page.file === 'matches.html') {
      for (const view of pages.filter(p => ['index.html','about.html','player.html'].includes(p.file))) {
        const body = (await read(`pages/${view.file}`)).replace('<script type="module" src="assets/library.mjs"></script>', '');
        content += `<template data-route="${view.file}" data-title="${view.title}">${body}</template>`;
      }
    }
    const html = layout.replace(/\{\{(\w+)\}\}/g, (_, key) => {
      if (key === 'content') return content;
      if (key === 'aboutCurrent') return page.file === 'about.html' ? ' aria-current="page"' : '';
      if (key === 'playerCurrent') return page.file === 'player.html' ? ' aria-current="page"' : '';
      if (key === 'matchesCurrent') return page.file === 'matches.html' ? ' aria-current="page"' : '';
      if (key === 'adminCurrent') return page.file === 'admin.html' ? ' aria-current="page"' : '';
      return page[key];
    });
    await writeFile(new URL(page.file, staging), html);
  }
  await cp(new URL('assets/', source), new URL('assets/', staging), { recursive: true });
  // Keep catalog URLs and original exports unchanged.
  const catalog = await read('pages/player.html');
  const gamePaths = new Set([...catalog.matchAll(/href="(assets\/games\/[^"]+\.html)"/g)].map(match => match[1]));
  for (const path of gamePaths) {
    if (!/^assets\/games\/(?:[A-Za-z0-9_-]+\/)*[A-Za-z0-9_-]+\.html$/.test(path)) throw new Error('Invalid game path: ' + path);
    const target = new URL(path, staging);
    const sourceHTML = await readFile(target, 'utf8');
    // Standalone games manage their own controls and saves.
    const html = ['assets/games/tidebreak.html', 'assets/games/moonshine-trail.html'].includes(path) ? sourceHTML
      : gameDisplay(adaptGameHaptics(sourceHTML, path), path);
    // A copied HTML export can still render its setup screen without its rules.
    for (const [, ref] of html.matchAll(/<(?:script|link)\b[^>]*?\b(?:src|href)=["']([^"']+)["']/gi)) {
      const asset = new URL(ref, target);
      if (!asset.href.startsWith(staging.href)) throw new Error('Unexpected game dependency: ' + ref);
      const file = await readFile(asset).catch(() => null);
      if (!file?.length) throw new Error('Missing dependency for ' + path + ': ' + ref);
    }
    await writeFile(target, html);
  }
  await writeFile(new URL('assets/preview-services.json', staging), JSON.stringify(services));
  if (inviteOnly) {
    const worker = await readFile(new URL('./beta/entry.mjs', import.meta.url), 'utf8');
    await writeFile(new URL('_worker.js', staging), worker.replaceAll('__BETA_ORIGIN__', origin));
  }
  await rename(staging, output);
} finally {
  await rm(staging, { recursive: true, force: true });
}
console.log(`Built ${pages.length} pages in web-portal/dist.`);
