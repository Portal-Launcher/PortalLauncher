// See README.md. Serves the page that traces the badges and keeps what it makes; --pack makes the shipped files of it.
import { createServer } from 'node:http';
import { readFileSync, writeFileSync, mkdirSync, copyFileSync, existsSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { dirname, join, basename } from 'node:path';
import { fileURLToPath } from 'node:url';
import { tmpdir } from 'node:os';
import { marks } from './marks.js';

const here = dirname(fileURLToPath(import.meta.url));
const made = process.env.BADGES_OUT || join(tmpdir(), 'portal-badges');
const shipped = join(here, '../../../../launcher/qml/Portal/images/badges');
mkdirSync(made, { recursive: true });

const grainy = ['christmas'];
// --pack: into the launcher, and with a folder after it (the website's src/static/badges) into that one as well
const packed = process.argv.indexOf('--pack');
if (packed > 0) {
  const site = process.argv[packed + 1];
  mkdirSync(shipped, { recursive: true });
  const ff = (...args) => execFileSync('ffmpeg', ['-y', '-loglevel', 'error', ...args]);
  for (const id of Object.keys(marks)) {
    let from = join(made, `${id}.png`);
    if (!existsSync(from)) continue;
    // The chest has a lot of white next to light, which comes out grainy, and the small files smear grain
    if (grainy.includes(id)) {
      const clean = join(made, `${id}-clean.png`);
      ff('-i', from, '-filter_complex', '[0]split[a][b];[a]alphaextract[m];[b]format=gbrp,nlmeans=s=4.5:p=5:r=9[c];[c][m]alphamerge', '-frames:v', '1', clean);
      from = clean;
    }
    ff('-i', from, '-c:v', 'libwebp', '-quality', '88', '-compression_level', '6', join(shipped, `${id}-large.webp`));
    ff('-i', from, '-vf', 'scale=672:504:flags=lanczos', '-c:v', 'libwebp', '-quality', '84', '-compression_level', '6', join(shipped, `${id}.webp`));
    if (site) {
      ff('-i', from, '-frames:v', '1', '-vf', 'crop=iw/8:ih/6:0:0,scale=240:240:flags=lanczos', '-c:v', 'libwebp', '-quality', '86', '-compression_level', '6', join(site, `${id}.webp`));
      ff('-i', from, '-c:v', 'libwebp', '-quality', '86', '-compression_level', '6', join(site, `${id}-turn.webp`));
      for (const on of ['', '-light']) ff('-i', join(made, `${id}-mark${on}.png`), '-c:v', 'libwebp', '-lossless', '1', join(site, `${id}-mark${on}.webp`));
    }
    for (const mark of [`${id}-mark.png`, `${id}-mark-light.png`]) copyFileSync(join(made, mark), join(shipped, mark));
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
