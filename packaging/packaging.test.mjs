// Tests for the packaging tables and scripts that run outside containers, and the facts the
// three package recipes must agree on. Run with `npm run test:packaging`.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { existsSync, mkdirSync, mkdtempSync, readFileSync, readdirSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join } from 'node:path';
import { test } from 'node:test';
import { fileURLToPath } from 'node:url';

const packaging = dirname(fileURLToPath(import.meta.url));
const root = dirname(packaging);
const scripts = join(packaging, 'scripts');
const flatpak = join(packaging, 'flatpak');

/** Runs a packaging script and returns its status and output. */
function run(script, args, env = {}, dir = scripts) {
  const result = spawnSync(join(dir, script), args, { encoding: 'utf8', env: { ...process.env, ...env } });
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
    filename: 'faristol_1.2.0_amd64-ubuntu26.04.deb', label: 'Faristol DEB for Kubuntu 26.04 (amd64)',
  });
  assert.equal(info('fedora-rpm').filename, 'faristol-1.2.0-1.fc44.x86_64.rpm');
  assert.equal(info('fedora-rpm').nativeVersion, '1.2.0-1.fc44');
  assert.equal(info('arch-pkg').filename, 'faristol-1.2.0-1-x86_64.pkg.tar.zst');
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
    assert.notEqual(run('image-id.sh', [format], { FARISTOL_PACKAGE_REFRESH: '2026-W49' }).stdout, id.stdout);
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
  const spec = readFileSync(join(packaging, 'rpm/faristol.spec'), 'utf8');
  const files = spec.split('%files\n')[1].trim().split('\n');
  assert.ok(files.includes('%license LICENSE'));
  const applicationFiles = files.filter(line => line !== '%license LICENSE')
    .map(line => line.replace('%{_bindir}', 'bin').replace('%{_datadir}', 'share').replace(/%\{app_id\}/g, 'com.canpicasoft.faristol'));
  assert.deepEqual(applicationFiles, rows('installed-files.txt'));
});

test('the CMake install rules install the files of packaging/installed-files.txt', () => {
  const cmake = readFileSync(join(root, 'CMakeLists.txt'), 'utf8');
  const destinations = {
    KDE_INSTALL_TARGETS_DEFAULT_ARGS: 'bin/faristol',
    KDE_INSTALL_APPDIR: 'share/applications/com.canpicasoft.faristol.desktop',
    'KDE_INSTALL_ICONDIR}/hicolor/scalable/apps': 'share/icons/hicolor/scalable/apps/com.canpicasoft.faristol.svg',
    KDE_INSTALL_METAINFODIR: 'share/metainfo/com.canpicasoft.faristol.metainfo.xml',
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
      if (!match[1].startsWith('com.canpicasoft.faristol')) imports.add(match[1]);
    }
  }
  for (const module of imports) assert.ok(modules.includes(module), `${module} is missing from packaging/runtime-modules.txt`);
});

test('the RPM requires every QML module of packaging/runtime-modules.txt', () => {
  const spec = readFileSync(join(packaging, 'rpm/faristol.spec'), 'utf8');
  const required = new Set([...spec.matchAll(/^Requires:\s+qt6qml\(([^)]+)\)/gm)].map(match => match[1]));
  for (const line of rows('runtime-modules.txt')) {
    const [kind, path] = line.split('\t');
    if (kind === 'qml') assert.ok(required.has(path), `the spec does not require qt6qml(${path})`);
  }
});

test('the Flatpak build rejects a missing or unpackageable version before it builds', () => {
  const head = spawnSync('git', ['rev-parse', 'HEAD'], { cwd: root, encoding: 'utf8' }).stdout.trim();
  const work = mkdtempSync(join(tmpdir(), 'faristol-flatpak-'));
  try {
    // Stand-ins for the Flatpak tools record any call, so a usage error must leave no marker.
    const marker = join(work, 'called');
    for (const tool of ['flatpak', 'flatpak-builder']) {
      writeFileSync(join(work, tool), `#!/bin/sh\ntouch '${marker}'\nexit 1\n`, { mode: 0o755 });
    }
    const env = { PATH: `${work}:${process.env.PATH}` };
    const usage = run('build.sh', [head, join(work, 'out')], env, flatpak);
    assert.equal(usage.status, 2);
    assert.match(usage.stderr, /<full Git commit> <version> <output directory>/);
    for (const version of ['1.2', '1.2.0+b']) {
      assert.equal(run('build.sh', [head, version, join(work, 'out')], env, flatpak).status, 2, version);
    }
    assert.equal(existsSync(marker), false);
    assert.equal(existsSync(join(work, 'out')), false);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test('the versioned Flatpak manifest passes the version to the faristol module only', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-manifest-'));
  try {
    const source = join(flatpak, 'com.canpicasoft.faristol.json');
    const output = join(work, 'manifest.json');
    const result = run('versioned-manifest.sh', ['1.2.0-rc.1', source, output], {}, flatpak);
    assert.equal(result.status, 0, result.stderr);
    const original = JSON.parse(readFileSync(source, 'utf8'));
    const versioned = JSON.parse(readFileSync(output, 'utf8'));
    const faristol = original.modules.find(module => module.name === 'faristol');
    faristol['config-opts'].push('-DFARISTOL_VERSION=1.2.0-rc.1');
    assert.deepEqual(versioned, original);
    assert.equal(run('versioned-manifest.sh', ['1.2.0'], {}, flatpak).status, 2);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

const makeDmg = join(packaging, 'macos', 'make-dmg.sh');

/** Sources make-dmg.sh and runs one of its functions, as the script itself would. */
function dmgFunction(name, args, env = {}) {
  const result = spawnSync('bash', ['-c', 'source "$1" && shift && "$@"', 'bash', makeDmg, name, ...args],
    { encoding: 'utf8', env: { ...process.env, ...env } });
  return { status: result.status, stdout: result.stdout, stderr: result.stderr };
}

/** The bundle paths make-dmg.sh requires after macdeployqt, relative to Faristol.app. */
function bundleItems() {
  const items = [];
  for (const [kind, path] of rows('runtime-modules.txt').map(line => line.split('\t'))) {
    if (kind === 'qml' && path !== 'org.kde.desktop') items.push(`Contents/Resources/qml/${path.replace(/\./g, '/')}/qmldir`);
    if (kind === 'plugin') items.push(`Contents/PlugIns/${path.replace(/\.so$/, '.dylib')}`);
  }
  return [...items, 'Contents/PlugIns/tls/libqopensslbackend.dylib',
    'Contents/Frameworks/libcrypto.3.dylib', 'Contents/Frameworks/libKF6SyntaxHighlighting.6.dylib',
    'Contents/Frameworks/libqt6keychain.1.dylib'];
}

test('the macOS bundle check names each runtime item that macdeployqt did not deploy', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-app-'));
  try {
    const app = join(work, 'Faristol.app');
    const items = bundleItems();
    assert.ok(items.includes('Contents/Resources/qml/org/kde/kirigamiaddons/formcard/qmldir'));
    assert.ok(!items.some(item => item.includes('org/kde/desktop')));
    for (const item of items) {
      mkdirSync(dirname(join(app, item)), { recursive: true });
      writeFileSync(join(app, item), '');
    }
    const complete = dmgFunction('check_bundle', [app]);
    assert.equal(complete.status, 0, complete.stderr);
    for (const item of items) {
      rmSync(join(app, item));
      const missing = dmgFunction('check_bundle', [app]);
      assert.equal(missing.status, 1, item);
      const name = item.includes('/Frameworks/') ? item.replace(/^.*\/(lib)?|\.\d+\.dylib$/g, '') : item;
      assert.ok(missing.stderr.includes(name), `${name} is not named in: ${missing.stderr}`);
      assert.equal(missing.stderr.match(/^missing: /gm).length, 1, missing.stderr);
      writeFileSync(join(app, item), '');
    }
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test('the macOS dmg script skips signing unless every Apple secret is set', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-sign-'));
  try {
    // Stand-ins for the signing tools record any call, so a skipped step must leave no marker.
    const marker = join(work, 'called');
    for (const tool of ['security', 'codesign', 'xcrun', 'hdiutil']) {
      writeFileSync(join(work, tool), `#!/bin/sh\ntouch '${marker}'\nexit 1\n`, { mode: 0o755 });
    }
    const secrets = ['APPLE_CERTIFICATE_P12_BASE64', 'APPLE_CERTIFICATE_PASSWORD', 'APPLE_SIGNING_IDENTITY',
      'APPLE_ID', 'APPLE_TEAM_ID', 'APPLE_APP_SPECIFIC_PASSWORD'];
    const none = Object.fromEntries(secrets.map(name => [name, '']));
    const cases = [none, ...secrets.map(unset => ({ ...Object.fromEntries(secrets.map(name => [name, 'secret-value'])), [unset]: '' }))];
    for (const env of cases) {
      const result = dmgFunction('sign_and_notarize', [join(work, 'Faristol.app'), join(work, 'faristol.dmg')],
        { ...env, PATH: `${work}:${process.env.PATH}` });
      assert.equal(result.status, 0, result.stderr);
      assert.equal(result.stdout, 'Signing skipped: Apple secrets not set\n');
      assert.ok(!`${result.stdout}${result.stderr}`.includes('secret-value'));
      // --require-signing turns the same skip into a failure.
      const required = dmgFunction('sign_and_notarize', [join(work, 'Faristol.app'), join(work, 'faristol.dmg')],
        { ...env, require_signing: '1', PATH: `${work}:${process.env.PATH}` });
      assert.equal(required.status, 1);
      assert.equal(required.stdout, '');
      assert.match(required.stderr, /^FAIL: signing is required, but an Apple secret is not set$/m);
      assert.ok(!`${required.stdout}${required.stderr}`.includes('secret-value'));
    }
    assert.equal(existsSync(marker), false);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test('the macOS dmg script rejects missing arguments and unpackageable versions', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-dmg-'));
  try {
    const app = join(work, 'Faristol.app');
    mkdirSync(app);
    const usage = spawnSync(makeDmg, [], { encoding: 'utf8' });
    assert.equal(usage.status, 2);
    assert.match(usage.stderr, /--app <Faristol\.app> --version <semver> --craft-root <dir> --out-dir <dir> \[--require-signing\]/);
    const bad = spawnSync(makeDmg, ['--app', app, '--version', '1.2', '--craft-root', work, '--out-dir', join(work, 'out')],
      { encoding: 'utf8' });
    assert.equal(bad.status, 2);
    assert.equal(existsSync(join(work, 'out')), false);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

const macos = join(packaging, 'macos');

/** Sources a macOS script and runs one of its functions, as the script itself would. */
function macosFunction(script, name, args, env = {}) {
  const result = spawnSync('bash', ['-c', 'source "$1" && shift && "$@"', 'bash', join(macos, script), name, ...args],
    { encoding: 'utf8', env: { ...process.env, ...env } });
  return { status: result.status, stdout: result.stdout, stderr: result.stderr };
}

test('the Craft setup accepts Qt 6.10 or later only', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-craft-'));
  try {
    const prefix = join(work, 'prefix');
    mkdirSync(join(prefix, 'bin'), { recursive: true });
    const tool = (name, version) => writeFileSync(join(prefix, 'bin', name), `#!/bin/sh\necho '${version}'\n`, { mode: 0o755 });
    const check = () => macosFunction('craft.sh', 'check_qt', [prefix]);
    const none = check();
    assert.equal(none.status, 1);
    assert.match(none.stderr, /no qtpaths or qmake/);
    for (const [version, status] of [['6.9.3', 1], ['5.15.17', 1], ['6.10.0', 0], ['6.12.0', 0], ['7.0', 0], ['six', 1]]) {
      tool('qtpaths', version);
      const result = check();
      assert.equal(result.status, status, `${version}: ${result.stderr}`);
      if (status) assert.match(result.stderr, version === 'six' ? /is not a Qt version/ : /is older than 6\.10/);
      else assert.match(result.stdout, new RegExp(`^ok: Qt ${version.replace(/\./g, '\\.')} in `));
    }
    // qmake answers when there is no qtpaths.
    rmSync(join(prefix, 'bin', 'qtpaths'));
    tool('qmake', '6.9.0');
    assert.equal(check().status, 1);
    const usage = spawnSync(join(macos, 'craft.sh'), [], { encoding: 'utf8' });
    assert.equal(usage.status, 2);
    assert.match(usage.stderr, /--root <dir>/);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test('the Craft package list names blueprints only', () => {
  const packages = rows('macos/craft-packages.txt');
  assert.ok(packages.length > 0);
  for (const name of packages) assert.match(name, /^[a-z0-9-]+(\/[a-z0-9-]+)+$/, name);
  for (const name of ['libs/qt6/qtbase', 'libs/qt6/qtmultimedia', 'libs/ffmpeg', 'libs/openssl',
    'kde/frameworks/tier1/kirigami', 'kde/unreleased/kirigami-addons', 'kde/frameworks/tier1/syntax-highlighting']) {
    assert.ok(packages.includes(name), name);
  }
});

test('the Breeze icon theme script refuses an archive with another SHA-256', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-breeze-'));
  try {
    const archive = join(work, 'breeze-icons.tar.xz');
    writeFileSync(archive, 'not the release');
    const out = join(work, 'out');
    const result = spawnSync(join(macos, 'breeze-icons.sh'), [out],
      { encoding: 'utf8', env: { ...process.env, BREEZE_ICONS_ARCHIVE: archive } });
    assert.equal(result.status, 1);
    assert.match(result.stderr, /has SHA-256 [0-9a-f]{64}, not 3e14087f/);
    assert.equal(result.stdout, '');
    assert.deepEqual(readdirSync(out), []);
    assert.equal(spawnSync(join(macos, 'breeze-icons.sh'), [], { encoding: 'utf8' }).status, 2);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test('the Breeze icon theme script writes index.theme as the breeze-icons build does', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-breeze-'));
  try {
    writeFileSync(join(work, 'breeze.theme.in'), '[Icon Theme]\nName=Breeze\n');
    writeFileSync(join(work, 'commonthemeinfo.theme.in'), 'Directories=actions/16\n');
    const result = macosFunction('breeze-icons.sh', 'theme_index', [work]);
    assert.equal(result.status, 0, result.stderr);
    assert.equal(readFileSync(join(work, 'index.theme'), 'utf8'), '[Icon Theme]\nName=Breeze\nDirectories=actions/16\n');
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});

test('the macOS build script rejects missing arguments and root', () => {
  const work = mkdtempSync(join(tmpdir(), 'faristol-macos-build-'));
  try {
    const script = join(macos, 'ci-build.sh');
    const usage = spawnSync(script, [], { encoding: 'utf8' });
    assert.equal(usage.status, 2);
    assert.match(usage.stderr, /--craft-root <dir> --version <semver> --build-dir <dir>/);
    // A stand-in for id reports root.
    writeFileSync(join(work, 'id'), '#!/bin/sh\necho 0\n', { mode: 0o755 });
    const build = join(work, 'build');
    const root = spawnSync(script, ['--craft-root', work, '--version', '1.2.0', '--build-dir', build],
      { encoding: 'utf8', env: { ...process.env, PATH: `${work}:${process.env.PATH}` } });
    assert.equal(root.status, 1);
    assert.match(root.stderr, /other than root/);
    assert.equal(existsSync(build), false);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});
