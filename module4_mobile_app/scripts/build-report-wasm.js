/**
 * Compiles the reports (core/report with libkg, libxlsxwriter and zlib) to
 * WebAssembly for the web build and the tests, like build-kg-wasm.js.
 *
 * The sources of the two libraries are downloaded once, in fixed versions with
 * a checksum, into modules/session-report/vendor/. Writes
 * modules/session-report/src/generated/reportWasm.ts. Neither is in the
 * repository. Compiling takes about a minute, and only after a change.
 *
 * Project Team: Ibrahim Halil Dogan, Mert Canoglu, Cem Baygin, Cansu Bulut, Mertalp Ovali
 */

const { execFileSync } = require('child_process');
const crypto = require('crypto');
const fs = require('fs');
const path = require('path');

const moduleDir = path.resolve(__dirname, '..', 'modules', 'session-report');
const vendorDir = path.join(moduleDir, 'vendor');
const coreDir = path.resolve(__dirname, '..', '..', 'core');
const outFile = path.join(moduleDir, 'src', 'generated', 'reportWasm.ts');

/** The version and checksum of libxlsxwriter are also in android/CMakeLists.txt. */
const LIBRARIES = {
  libxlsxwriter: {
    url: 'https://github.com/jmcnamara/libxlsxwriter/archive/refs/tags/v1.2.5.tar.gz',
    sha256: '41b7d307d7b579dada6a007b97b0b74d2e3068e1cf3f8b4a7774421873477215',
  },
  zlib: {
    url: 'https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz',
    sha256: '9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23',
  },
};

const sha256 = (data) => crypto.createHash('sha256').update(data).digest('hex');

/** Downloads and unpacks a library unless this version is there already. */
async function fetchLibrary(name) {
  const { url, sha256: expected } = LIBRARIES[name];
  const dir = path.join(vendorDir, name);
  const mark = path.join(dir, 'sha256');
  if (fs.existsSync(mark) && fs.readFileSync(mark, 'utf8') === expected) {
    return dir;
  }
  const response = await fetch(url);
  if (!response.ok) {
    throw new Error(`${url}: ${response.status} ${response.statusText}`);
  }
  const archive = Buffer.from(await response.arrayBuffer());
  if (sha256(archive) !== expected) {
    throw new Error(`${url} has an unexpected content (SHA-256 ${sha256(archive)})`);
  }
  fs.rmSync(dir, { recursive: true, force: true });
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, 'source.tar.gz'), archive);
  execFileSync('tar', ['-xzf', 'source.tar.gz', '--strip-components=1'], { cwd: dir });
  // The tests and examples of libxlsxwriter are most of its size.
  ['source.tar.gz', 'test', 'examples', 'docs', 'contrib'].forEach((name) => (
    fs.rmSync(path.join(dir, name), { recursive: true, force: true })
  ));
  fs.writeFileSync(mark, expected);
  return dir;
}

/** The .c and .h files of a folder; with @p names only these .c files. */
function readFiles(dir, names) {
  return Object.fromEntries(fs.readdirSync(dir)
    .filter((name) => name.endsWith('.h') || (name.endsWith('.c') && (!names || names.includes(name))))
    .map((name) => [name, fs.readFileSync(path.join(dir, name), 'utf8').replace(/\r\n/g, '\n')]));
}

async function main() {
  const own = {
    include: {
      kg: readFiles(path.join(coreDir, 'include', 'kg')),
      kg_report: readFiles(path.join(coreDir, 'report', 'include', 'kg_report')),
    },
    core: readFiles(path.join(coreDir, 'src')),
    report: readFiles(path.join(coreDir, 'report', 'src')),
  };
  const { version } = require('../package-lock.json').packages['node_modules/@yowasp/clang'];
  const script = fs.readFileSync(__filename, 'utf8').replace(/\r\n/g, '\n');
  const hash = sha256(JSON.stringify([own, version, script]));
  if (fs.existsSync(outFile) && fs.readFileSync(outFile, 'utf8').includes(hash)) {
    return;
  }

  const xlsx = await fetchLibrary('libxlsxwriter');
  const zlib = await fetchLibrary('zlib');
  const files = {
    ...own,
    xlsx: {
      include: {
        ...readFiles(path.join(xlsx, 'include')),
        xlsxwriter: {
          ...readFiles(path.join(xlsx, 'include', 'xlsxwriter')),
          third_party: readFiles(path.join(xlsx, 'include', 'xlsxwriter', 'third_party')),
        },
      },
      src: readFiles(path.join(xlsx, 'src')),
      minizip: readFiles(path.join(xlsx, 'third_party', 'minizip'), ['ioapi.c', 'zip.c']),
      md5: readFiles(path.join(xlsx, 'third_party', 'md5')),
    },
    zlib: readFiles(zlib, ['adler32.c', 'compress.c', 'crc32.c', 'deflate.c', 'trees.c', 'zutil.c']),
  };
  const sources = [];
  const collect = (tree, prefix) => Object.entries(tree).forEach(([name, content]) => {
    if (typeof content !== 'string') {
      collect(content, `${prefix}${name}/`);
    } else if (name.endsWith('.c')) {
      sources.push(prefix + name);
    }
  });
  collect(files, '');

  console.log('Compiling the reports to WebAssembly (about a minute)...');
  const { runClang } = await import('@yowasp/clang');
  const output = await runClang([
    // Without -Werror: the warnings of the libraries are not ours. CMake checks our files.
    'clang', '-std=gnu11', '-O1', '-w', '-ffp-contract=off', '-ffunction-sections',
    // Workbooks in memory instead of temporary files.
    '-DUSE_FMEMOPEN', '-DUSE_STANDARD_TMPFILE', '-DNOCRYPT', '-DHAVE_UNISTD_H',
    '-Iinclude', '-Icore', '-Izlib', '-Ixlsx/include', '-Ixlsx/minizip', ...sources,
    // libxlsxwriter needs more than the 64 KB of stack that are usual here.
    '-mexec-model=reactor', '-Wl,--gc-sections,--strip-all,--stack-first,-z,stack-size=1048576',
    ...['malloc', 'free', 'kg_report_from_csv'].map((name) => `-Wl,--export=${name}`),
    '-o', 'report.wasm',
  ], files, { stderr: (bytes) => bytes !== null && process.stderr.write(bytes) });

  const wasm = Buffer.from(output['report.wasm']);
  fs.mkdirSync(path.dirname(outFile), { recursive: true });
  fs.writeFileSync(outFile, [
    '/* eslint-disable */',
    '// Generated by scripts/build-report-wasm.js from core/. Not in the repository.',
    `// ${hash}`,
    `export const REPORT_WASM_BASE64 = '${wasm.toString('base64')}';`,
    '',
  ].join('\n'));
  console.log(`Reports as WebAssembly: ${(wasm.length / 1024).toFixed(0)} KB`);
}

main().catch((e) => {
  console.error(e);
  process.exit(1);
});
