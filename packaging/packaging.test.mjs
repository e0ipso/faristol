// Tests for the packaging tables and scripts that run outside containers, and the facts the
// three package recipes must agree on. Run with `npm run test:packaging`.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { readFileSync, readdirSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const packaging = dirname(fileURLToPath(import.meta.url));
const root = dirname(packaging);
const scripts = join(packaging, 'scripts');

/** Runs a packaging script and returns its status and output. */
function run(script, args, env = {}) {
  const result = spawnSync(join(scripts, script), args, { encoding: 'utf8', env: { ...process.env, ...env } });
  return { status: result.status, stdout: result.stdout, stderr: result.stderr };
}

/** The non-comment, non-blank lines of a packaging file. */
function rows(file) {
  return readFileSync(join(packaging, file), 'utf8').split('\n').filter(line => line && !line.startsWith('#'));
}

const formats = run('formats.sh', ['ids']).stdout.trim().split('\n');

test('formats.tsv has the three release formats', () => {
  assert.deepEqual(formats, ['kubuntu-deb', 'fedora-rpm', 'arch-pkg']);
  assert.deepEqual(JSON.parse(run('formats.sh', ['matrix']).stdout), {
    include: [
      { format: 'kubuntu-deb', target: 'Kubuntu 26.04' },
      { format: 'fedora-rpm', target: 'Fedora 44' },
      { format: 'arch-pkg', target: 'Arch Linux' },
    ],
  });
});

test('formats.sh info names each package of a release', () => {
  const info = format => JSON.parse(run('formats.sh', ['info', format, '1.2.0']).stdout);
  assert.deepEqual(info('kubuntu-deb'), {
    format: 'kubuntu-deb', version: '1.2.0', nativeVersion: '1.2.0', architecture: 'amd64',
    filename: 'joplin-folio_1.2.0_amd64-ubuntu26.04.deb', label: 'Joplin Folio DEB for Kubuntu 26.04 (amd64)',
  });
  assert.equal(info('fedora-rpm').filename, 'joplin-folio-1.2.0-1.fc44.x86_64.rpm');
  assert.equal(info('fedora-rpm').nativeVersion, '1.2.0-1.fc44');
  assert.equal(info('arch-pkg').filename, 'joplin-folio-1.2.0-1-x86_64.pkg.tar.zst');
  assert.equal(info('arch-pkg').nativeVersion, '1.2.0-1');
});

test('pre-releases sort before their release in every format', () => {
  assert.equal(JSON.parse(run('formats.sh', ['info', 'kubuntu-deb', '1.2.0-rc.1']).stdout).nativeVersion, '1.2.0~rc1');
  assert.equal(JSON.parse(run('formats.sh', ['info', 'fedora-rpm', '1.2.0-beta']).stdout).nativeVersion, '1.2.0~beta-1.fc44');
  assert.equal(JSON.parse(run('formats.sh', ['info', 'arch-pkg', '1.2.0-rc.2']).stdout).nativeVersion, '1.2.0rc2-1');
});

test('versions that cannot be packaged are usage errors', () => {
  for (const version of ['1.2', '1.2.0+build.1', '1.2.0-rc.01', '1.2.0-rc.0', '1.2.0-rc1', '01.2.0', '']) {
    const result = run('native-version.sh', [version]);
    assert.equal(result.status, 2, version);
    assert.equal(result.stdout, '', version);
  }
  assert.equal(run('formats.sh', ['info', 'kubuntu-deb', '1.2.0+build.1']).status, 2);
});

test('formats.sh rejects unknown formats, fields and commands', () => {
  for (const args of [['field', 'nope', 'id'], ['field', 'kubuntu-deb', 'nope'], ['info', 'nope', '1.0.0'], ['bogus'], []]) {
    const result = run('formats.sh', args);
    assert.equal(result.status, 2, args.join(' '));
    assert.equal(result.stdout, '', args.join(' '));
  }
});

test('the image identity follows the Dockerfile, its copied files and the refresh key', () => {
  for (const format of formats) {
    const id = run('image-id.sh', [format]);
    assert.equal(id.status, 0, id.stderr);
    assert.match(id.stdout, /^[0-9a-f]{64}\n$/);
    assert.equal(run('image-id.sh', [format]).stdout, id.stdout);
    assert.notEqual(run('image-id.sh', [format], { FOLIO_PACKAGE_REFRESH: '2026-W49' }).stdout, id.stdout);
  }
  assert.notEqual(run('image-id.sh', ['kubuntu-deb']).stdout, run('image-id.sh', ['fedora-rpm']).stdout);
  assert.equal(run('image-id.sh', ['nope']).status, 2);
});

test('every Dockerfile pins its base image by digest and has target and build stages', () => {
  for (const format of formats) {
    const dockerfile = readFileSync(join(packaging, run('formats.sh', ['field', format, 'dockerfile']).stdout.trim()), 'utf8');
    const from = dockerfile.split('\n').filter(line => /^FROM /i.test(line));
    assert.match(from[0], /^FROM \S+:\S+@sha256:[0-9a-f]{64} AS target$/, format);
    assert.deepEqual(from.slice(1), ['FROM target AS build'], format);
  }
});

test('the RPM %files list includes the license and the application files', () => {
  const spec = readFileSync(join(packaging, 'rpm/joplin-folio.spec'), 'utf8');
  const files = spec.split('%files\n')[1].trim().split('\n');
  assert.ok(files.includes('%license LICENSE'));
  const applicationFiles = files.filter(line => line !== '%license LICENSE')
    .map(line => line.replace('%{_bindir}', 'bin').replace('%{_datadir}', 'share').replace(/%\{app_id\}/g, 'com.canpicasoft.joplin-folio'));
  assert.deepEqual(applicationFiles, rows('installed-files.txt'));
});

test('the CMake install rules install the files of packaging/installed-files.txt', () => {
  const cmake = readFileSync(join(root, 'CMakeLists.txt'), 'utf8');
  const destinations = {
    KDE_INSTALL_TARGETS_DEFAULT_ARGS: 'bin/joplin-folio',
    KDE_INSTALL_APPDIR: 'share/applications/com.canpicasoft.joplin-folio.desktop',
    'KDE_INSTALL_ICONDIR}/hicolor/scalable/apps': 'share/icons/hicolor/scalable/apps/com.canpicasoft.joplin-folio.svg',
    KDE_INSTALL_METAINFODIR: 'share/metainfo/com.canpicasoft.joplin-folio.metainfo.xml',
  };
  const installs = cmake.split('\n').filter(line => /^\s*install\(/.test(line));
  assert.equal(installs.length, rows('installed-files.txt').length);
  for (const [destination, file] of Object.entries(destinations)) {
    assert.ok(installs.some(line => line.includes(destination)), destination);
    assert.ok(rows('installed-files.txt').includes(file), file);
  }
});

test('every QML module the app imports is a run-time module of the packages', () => {
  const modules = rows('runtime-modules.txt').map(line => line.split('\t')).filter(([kind]) => kind === 'qml').map(([, path]) => path);
  const imports = new Set();
  for (const file of readdirSync(join(root, 'src')).filter(name => name.endsWith('.qml'))) {
    for (const match of readFileSync(join(root, 'src', file), 'utf8').matchAll(/^import ([A-Za-z][\w.]*)/gm)) {
      if (!match[1].startsWith('com.canpicasoft.folio')) imports.add(match[1]);
    }
  }
  for (const module of imports) assert.ok(modules.includes(module), `${module} is missing from packaging/runtime-modules.txt`);
});

test('the RPM requires every QML module of packaging/runtime-modules.txt', () => {
  const spec = readFileSync(join(packaging, 'rpm/joplin-folio.spec'), 'utf8');
  const required = new Set([...spec.matchAll(/^Requires:\s+qt6qml\(([^)]+)\)/gm)].map(match => match[1]));
  for (const line of rows('runtime-modules.txt')) {
    const [kind, path] = line.split('\t');
    if (kind === 'qml') assert.ok(required.has(path), `the spec does not require qt6qml(${path})`);
  }
});
