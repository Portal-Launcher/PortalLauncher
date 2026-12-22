// See README.md. Serves the page that traces the badges and keeps what it makes; --pack makes the shipped files of it.
import { createServer } from 'node:http';
import { readFileSync, writeFileSync, mkdirSync, copyFileSync, existsSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { dirname, join, basename } from 'node:path';
import { fileURLToPath } from 'node:url';
import { tmpdir } from 'node:os';
import { firsts } from './firsts.js';

const here = dirname(fileURLToPath(import.meta.url));
const made = process.env.BADGES_OUT || join(tmpdir(), 'portal-badges');
const shipped = join(here, '../../../../launcher/qml/Portal/images/badges');
mkdirSync(made, { recursive: true });

if (process.argv.includes('--pack')) {
  mkdirSync(shipped, { recursive: true });
  const ff = (...args) => execFileSync('ffmpeg', ['-y', '-loglevel', 'error', ...args]);
  for (const id of ['early', 'staff']) {
    const from = join(made, `${id}.png`);
    if (!existsSync(from)) continue;
    ff('-i', from, '-c:v', 'libwebp', '-quality', '86', '-compression_level', '6', join(shipped, `${id}-large.webp`));
    ff('-i', from, '-vf', 'scale=672:504:flags=lanczos', '-c:v', 'libwebp', '-quality', '92', '-compression_level', '6', join(shipped, `${id}.webp`));
    for (const mark of [`${id}-mark.png`, `${id}-mark-light.png`]) copyFileSync(join(made, mark), join(shipped, mark));
  }
  const things = join(shipped, '../firsts');
  mkdirSync(things, { recursive: true });
  for (const key of Object.keys(firsts)) {
    const from = join(made, `first-${key}.png`);
    if (existsSync(from)) ff('-i', from, '-vf', 'scale=160:160:flags=lanczos', '-c:v', 'libwebp', '-quality', '90', '-compression_level', '6', join(things, `${key}.webp`));
  }
} else {
  const types = { html: 'text/html', js: 'text/javascript', glsl: 'text/plain' };
  createServer(async (req, res) => {
    const name = basename(new URL(req.url, 'http://x').pathname) || 'index.html';
    if (req.method === 'POST' && req.url.startsWith('/save/')) {
      const parts = [];
      for await (const part of req) parts.push(part);
      writeFileSync(join(made, name), Buffer.concat(parts));
      return res.end('ok');
    }
    try {
      res.setHeader('content-type', types[name.split('.').pop()] || 'application/octet-stream');
      res.setHeader('cache-control', 'no-store'); // a drawing changed a moment ago is the one to draw
      res.end(readFileSync(join(here, name)));
    } catch {
      res.statusCode = 404;
      res.end();
    }
  }).listen(8123, '127.0.0.1', () => console.log('http://localhost:8123, saving to', made));
}
