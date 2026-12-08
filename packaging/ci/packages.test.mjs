// Tests packaging/ci/packages.mjs, which ties release packages to the run and commit that
// checked them.
import assert from 'node:assert/strict';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, readFileSync, rmSync, symlinkSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterEach, beforeEach, describe, it } from 'node:test';
import { fileURLToPath } from 'node:url';
import { CHECKSUMS, dmgIdentity, identities, record, sha256, verify, writeChecksums } from './packages.mjs';

const cwd = fileURLToPath(new URL('../..', import.meta.url));
const VERSION = '0.2.0';
const REVISION = 'a'.repeat(40);
const RUN_ID = '12345';
const info = identities(VERSION, cwd);

let dir;
/** Writes a fake package and its record for every format, as the package legs do. */
function stage() {
  for (const item of info) {
    const file = join(dir, item.filename);
    writeFileSync(file, `package ${item.format}\n`);
    const stored = record({ format: item.format, version: VERSION, file, revision: REVISION, runId: RUN_ID, cwd });
    writeFileSync(join(dir, `${item.format}.json`), JSON.stringify(stored));
  }
}
const check = (overrides = {}) => verify({ dir, version: VERSION, revision: REVISION, runId: RUN_ID, cwd, ...overrides });
const recordFile = format => join(dir, `${format}.json`);
const edit = (format, change) => writeFileSync(recordFile(format), JSON.stringify({ ...JSON.parse(readFileSync(recordFile(format), 'utf8')), ...change }));

beforeEach(() => { dir = mkdtempSync(join(tmpdir(), 'faristol-packages-')); });
afterEach(() => rmSync(dir, { recursive: true, force: true }));

describe('identities', () => {
  it('follows the formats.tsv packages with the Flatpak bundle, then the macOS disk image', () => {
    assert.ok(info.length > 2);
    assert.deepEqual(info.at(-2), {
      format: 'flatpak', version: VERSION, nativeVersion: VERSION, filename: `faristol-${VERSION}-x86_64.flatpak`,
      architecture: 'x86_64', label: 'Faristol Flatpak for KDE Plasma (x86_64)',
    });
    assert.deepEqual(info.at(-1), {
      format: 'dmg', version: VERSION, nativeVersion: VERSION, filename: `faristol-${VERSION}-arm64.dmg`,
      architecture: 'arm64', label: 'Faristol disk image for macOS (Apple silicon, arm64)',
    });
    assert.deepEqual(dmgIdentity('1.2.0-rc.1').filename, 'faristol-1.2.0-rc.1-arm64.dmg');
  });
});

describe('record', () => {
  it('names the package, its identity, the commit, the run and the digest', () => {
    stage();
    const deb = info.find(item => item.format === 'kubuntu-deb');
    assert.deepEqual(JSON.parse(readFileSync(recordFile('kubuntu-deb'), 'utf8')), {
      format: 'kubuntu-deb', version: VERSION, nativeVersion: '0.2.0', architecture: 'amd64', label: deb.label,
      package: deb.filename, revision: REVISION, runId: RUN_ID, sha256: sha256(join(dir, deb.filename)),
    });
  });
  it('records the Flatpak bundle like a native package', () => {
    stage();
    const file = `faristol-${VERSION}-x86_64.flatpak`;
    assert.deepEqual(JSON.parse(readFileSync(recordFile('flatpak'), 'utf8')), {
      format: 'flatpak', version: VERSION, nativeVersion: VERSION, architecture: 'x86_64',
      label: 'Faristol Flatpak for KDE Plasma (x86_64)', package: file, revision: REVISION, runId: RUN_ID,
      sha256: sha256(join(dir, file)),
    });
  });
  it('records the macOS disk image like a native package', () => {
    stage();
    const file = `faristol-${VERSION}-arm64.dmg`;
    assert.deepEqual(JSON.parse(readFileSync(recordFile('dmg'), 'utf8')), {
      format: 'dmg', version: VERSION, nativeVersion: VERSION, architecture: 'arm64',
      label: 'Faristol disk image for macOS (Apple silicon, arm64)', package: file, revision: REVISION, runId: RUN_ID,
      sha256: sha256(join(dir, file)),
    });
  });
  it('refuses an unknown format, naming formats.tsv, the Flatpak bundle and the disk image', () => {
    assert.throws(() => record({ format: 'nope', version: VERSION, file: 'x', revision: REVISION, runId: RUN_ID, cwd }),
      /nope is not a format of packaging\/formats\.tsv, the Flatpak bundle or the macOS disk image/);
  });
  it('refuses a file that is not the format package, a short commit or a missing run', () => {
    const file = join(dir, 'other.deb');
    writeFileSync(file, '');
    assert.throws(() => record({ format: 'kubuntu-deb', version: VERSION, file, revision: REVISION, runId: RUN_ID, cwd }), /is not faristol_0.2.0/);
    const deb = join(dir, info[0].filename);
    writeFileSync(deb, '');
    assert.throws(() => record({ format: 'kubuntu-deb', version: VERSION, file: deb, revision: 'abc', runId: RUN_ID, cwd }), /full commit hash/);
    assert.throws(() => record({ format: 'kubuntu-deb', version: VERSION, file: deb, revision: REVISION, runId: '', cwd }), /run ID/);
  });
});

describe('verify', () => {
  it('accepts the packages of this run and writes SHA256SUMS', () => {
    stage();
    const packages = check();
    writeChecksums(dir, packages);
    const sums = readFileSync(join(dir, CHECKSUMS), 'utf8');
    const expected = info.map(item => item.filename).sort().map(name => `${sha256(join(dir, name))}  ${name}`);
    assert.deepEqual(sums.trimEnd().split('\n'), expected);
    assert.match(sums, new RegExp(`^[0-9a-f]{64}  faristol-${VERSION.replaceAll('.', '\\.')}-x86_64\\.flatpak$`, 'm'));
    assert.match(sums, new RegExp(`^[0-9a-f]{64}  faristol-${VERSION.replaceAll('.', '\\.')}-arm64\\.dmg$`, 'm'));
    const result = spawnSync('sha256sum', ['--check', '--strict', CHECKSUMS], { cwd: dir, encoding: 'utf8' });
    assert.equal(result.status, 0, result.stderr);
  });
  it('stops a package whose digest differs from its record', () => {
    stage();
    writeFileSync(join(dir, info[1].filename), 'a different package\n');
    assert.throws(() => check(), new RegExp(`${info[1].format}.json has sha256 .*, but the release needs`));
  });
  it('stops a disk image whose digest differs from its record, or a missing one', () => {
    const image = `faristol-${VERSION}-arm64.dmg`;
    stage();
    writeFileSync(join(dir, image), 'a different disk image\n');
    assert.throws(() => check(), /dmg\.json has sha256 .*, but the release needs/);
    stage();
    edit('dmg', { sha256: '0'.repeat(64) });
    assert.throws(() => check(), /dmg\.json has sha256 "0{64}"/);
    stage();
    rmSync(join(dir, image));
    assert.throws(() => check(), new RegExp(`Expected .*${image.replaceAll('.', '\\.')}.* found: `));
  });
  it('stops a package built from another commit', () => {
    stage();
    edit('arch-pkg', { revision: 'b'.repeat(40) });
    assert.throws(() => check(), /arch-pkg.json has revision "b{40}", but the release needs "a{40}"/);
  });
  it('stops a release whose commit is not a full hash', () => {
    stage();
    assert.throws(() => check({ revision: '' }), /not a full commit hash/);
  });
  it('stops packages of another run, version or label', () => {
    stage();
    assert.throws(() => check({ runId: '999' }), /has runId "12345", but the release needs "999"/);
    assert.throws(() => check({ version: '0.3.0' }), /Expected .*0.3.0/);
    edit('fedora-rpm', { label: 'Something else' });
    assert.throws(() => check(), /fedora-rpm.json has label/);
  });
  it('stops a missing package or record, and anything extra', () => {
    assert.throws(() => check(), /found: nothing/);
    stage();
    rmSync(join(dir, info[2].filename));
    assert.throws(() => check(), /Expected .* found: /);
    stage();
    writeFileSync(join(dir, 'extra.deb'), '');
    assert.throws(() => check(), /extra.deb/);
  });
  it('stops a missing, renamed or extra Flatpak bundle, and a missing flatpak.json', () => {
    const bundle = `faristol-${VERSION}-x86_64.flatpak`;
    stage();
    rmSync(join(dir, bundle));
    assert.throws(() => check(), new RegExp(`Expected .*${bundle}.* found: `));
    stage();
    rmSync(recordFile('flatpak'));
    assert.throws(() => check(), /Expected .*flatpak\.json.* found: /);
    stage();
    writeFileSync(join(dir, 'faristol-other.flatpak'), '');
    assert.throws(() => check(), /faristol-other\.flatpak/);
    rmSync(join(dir, 'faristol-other.flatpak'));
    rmSync(join(dir, bundle));
    writeFileSync(join(dir, `faristol-${VERSION}-aarch64.flatpak`), '');
    assert.throws(() => check(), /aarch64\.flatpak/);
  });
  it('stops a record that is not JSON, and a package that is a link', () => {
    stage();
    writeFileSync(recordFile('kubuntu-deb'), '{');
    assert.throws(() => check(), /kubuntu-deb.json is not valid JSON/);
    stage();
    rmSync(join(dir, info[0].filename));
    symlinkSync(join(dir, info[1].filename), join(dir, info[0].filename));
    assert.throws(() => check(), /is not a regular file/);
  });
});

describe('the command line', () => {
  const cli = args => spawnSync(process.execPath, [join(cwd, 'packaging/ci/packages.mjs'), ...args], { cwd, encoding: 'utf8' });
  it('verifies and writes SHA256SUMS, or exits 1', () => {
    stage();
    const args = ['verify', '--dir', dir, '--version', VERSION, '--revision', REVISION, '--run-id', RUN_ID];
    assert.equal(cli(args).status, 0);
    assert.match(readFileSync(join(dir, CHECKSUMS), 'utf8'), /^[0-9a-f]{64} {2}faristol/);
    rmSync(join(dir, CHECKSUMS));
    edit('kubuntu-deb', { sha256: '0'.repeat(64) });
    const failed = cli(args);
    assert.equal(failed.status, 1);
    assert.match(failed.stderr, /^error: .*kubuntu-deb.json has sha256/);
  });
  it('exits 2 on a usage error', () => {
    assert.equal(cli(['verify', '--dir', dir]).status, 2);
    assert.equal(cli(['bogus']).status, 2);
    assert.equal(cli(['verify', '--nope', 'x']).status, 2);
  });
});
