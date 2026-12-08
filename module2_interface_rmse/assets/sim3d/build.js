/**
 * Bundles src/sim3d.ts (three.js + the rigged lowpolyboy.glb model) into one
 * self-contained sim3d.bundle.js that the Qt web view loads offline.
 *
 * Only needed after changing src/ or the model:
 *   npm install && node build.js        (--check fails if the bundle is out of date)
 * The built bundle is committed, so running the interface needs no Node.js.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

const fs = require('fs');
const path = require('path');
const esbuild = require('esbuild');

const out = path.join(__dirname, 'sim3d.bundle.js');

async function main() {
  const result = await esbuild.build({
    entryPoints: [path.join(__dirname, 'src', 'sim3d.ts')],
    bundle: true,
    format: 'iife',
    minify: true,
    legalComments: 'none',
    target: ['es2022'],
    loader: { '.glb': 'base64' },
    write: false,
    logLevel: 'silent',
  });
  const text = result.outputFiles[0].text.replace(/<\/script/gi, '<\\/script');
  if (process.argv.includes('--check')) {
    const current = fs.existsSync(out) ? fs.readFileSync(out, 'utf8') : '';
    if (current.replace(/\r\n/g, '\n') !== text) {
      console.error('sim3d.bundle.js is out of date: run node build.js');
      process.exit(1);
    }
    return;
  }
  fs.writeFileSync(out, text);
  console.log(`sim3d.bundle.js ${(Buffer.byteLength(text) / 1024).toFixed(0)} KB`);
}

main();
