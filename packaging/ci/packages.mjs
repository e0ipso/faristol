/**
 * Ties each release package to the CI run and commit that built and checked it.
 *
 *   node packaging/ci/packages.mjs record --format <id> --version <semver> --file <package>
 *       --revision <commit> --run-id <id>
 *     Prints the package's record as JSON: its identity from packaging/scripts/formats.sh,
 *     the commit, the run ID and its SHA-256. A package leg stores it as <format>.json next to
 *     the package. The Flatpak bundle has no formats.tsv row: its fixed identity is format
 *     flatpak, the release version as native version, faristol-<version>-x86_64.flatpak and
 *     architecture x86_64 (see flatpakIdentity). The macOS disk image has no row either: its fixed
 *     identity is format dmg, the release version as native version, faristol-<version>-arm64.dmg
 *     and architecture arm64 (see dmgIdentity).
 *
 *   node packaging/ci/packages.mjs verify --dir <dir> --version <semver> --revision <commit>
 *       --run-id <id>
 *     Checks that DIR holds exactly one package and one record per format, the Flatpak bundle
 *     and the macOS disk image included, and that each record names this version, commit and run and the package's real
 *     SHA-256. Then writes DIR/SHA256SUMS. The release job runs this check before starting
 *     semantic-release.
 *
 * Every path is relative to the current directory, the checkout root. A failed check exits 1,
 * a usage error 2.
 */
import { execFileSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { lstatSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { parseArgs } from 'node:util';

export const CHECKSUMS = 'SHA256SUMS';
const FORMATS = 'packaging/scripts/formats.sh';
const HEX40 = /^[0-9a-f]{40}$/;

/**
 * One format's identity, as `formats.sh info` prints it.
 * @typedef {object} Identity
 * @property {string} format
 * @property {string} version
 * @property {string} nativeVersion
 * @property {string} filename
 * @property {string} architecture
 * @property {string} label
 */

/**
 * The identity of the Flatpak bundle of VERSION. Flatpak has no native version scheme, so the
 * native version is the release version.
 * @param {string} version
 * @returns {Identity}
 */
export function flatpakIdentity(version) {
  return {
    format: 'flatpak', version, nativeVersion: version, filename: `faristol-${version}-x86_64.flatpak`,
    architecture: 'x86_64', label: 'Faristol Flatpak for KDE Plasma (x86_64)',
  };
}

/**
 * The identity of the macOS disk image of VERSION, built for Apple silicon. A .dmg has no native
 * version scheme, so the native version is the release version.
 * @param {string} version
 * @returns {Identity}
 */
export function dmgIdentity(version) {
  return {
    format: 'dmg', version, nativeVersion: version, filename: `faristol-${version}-arm64.dmg`,
    architecture: 'arm64', label: 'Faristol disk image for macOS (Apple silicon, arm64)',
  };
}

/**
 * The identity of every format's package of VERSION: the formats.tsv packages, then the
 * Flatpak bundle, then the macOS disk image. formats.sh rejects a version it cannot package.
 * @param {string} version
 * @param {string} cwd the checkout root
 * @returns {Identity[]}
 */
export function identities(version, cwd) {
  const run = args => execFileSync(join(cwd, FORMATS), args, { cwd, encoding: 'utf8', stdio: ['ignore', 'pipe', 'pipe'] });
  const native = run(['ids']).split('\n').filter(Boolean).map(format => JSON.parse(run(['info', format, version])));
  return [...native, flatpakIdentity(version), dmgIdentity(version)];
}

/** @param {string} file */
export function sha256(file) {
  return createHash('sha256').update(readFileSync(file)).digest('hex');
}

/**
 * The record of one package.
 * @param {{ format: string, version: string, file: string, revision: string, runId: string, cwd: string }} options
 */
export function record({ format, version, file, revision, runId, cwd }) {
  const info = identities(version, cwd).find(item => item.format === format);
  if (!info) throw new Error(`${format} is not a format of packaging/formats.tsv, the Flatpak bundle or the macOS disk image`);
  if (!file.endsWith(`/${info.filename}`) && file !== info.filename) throw new Error(`${file} is not ${info.filename}`);
  if (!HEX40.test(revision)) throw new Error(`${revision} is not a full commit hash`);
  if (!runId) throw new Error('The run ID is required');
  const { filename, ...identity } = info;
  return { ...identity, package: filename, revision, runId, sha256: sha256(file) };
}

/**
 * Checks the packages and records in DIR, as the module comment says.
 * @param {{ dir: string, version: string, revision: string, runId: string, cwd: string }} options
 * @returns {{ name: string, sha256: string }[]} each package and its SHA-256
 */
export function verify({ dir, version, revision, runId, cwd }) {
  if (!HEX40.test(revision ?? '')) throw new Error(`The release revision ${JSON.stringify(revision)} is not a full commit hash`);
  if (!runId) throw new Error('The release run ID is required');
  const info = identities(version, cwd);
  const expected = info.flatMap(item => [item.filename, `${item.format}.json`]).sort();
  let found = [];
  try {
    found = readdirSync(dir).sort();
  } catch (error) {
    if (/** @type {NodeJS.ErrnoException} */ (error).code !== 'ENOENT') throw error;
  }
  if (found.join('\n') !== expected.join('\n')) {
    throw new Error(`Expected ${expected.join(', ')} in ${dir}, found: ${found.join(', ') || 'nothing'}`);
  }
  for (const name of expected) {
    if (!lstatSync(join(dir, name)).isFile()) throw new Error(`${dir}/${name} is not a regular file`);
  }
  return info.map(item => {
    const recordFile = `${item.format}.json`;
    let stored;
    try {
      stored = JSON.parse(readFileSync(join(dir, recordFile), 'utf8'));
    } catch (error) {
      throw new Error(`${dir}/${recordFile} is not valid JSON: ${error instanceof Error ? error.message : String(error)}`);
    }
    const digest = sha256(join(dir, item.filename));
    const want = {
      format: item.format, version, nativeVersion: item.nativeVersion, architecture: item.architecture,
      label: item.label, package: item.filename, revision, runId, sha256: digest,
    };
    for (const [key, value] of Object.entries(want)) {
      if (stored?.[key] !== value) {
        throw new Error(`${dir}/${recordFile} has ${key} ${JSON.stringify(stored?.[key])}, but the release needs ${JSON.stringify(value)}`);
      }
    }
    return { name: item.filename, sha256: digest };
  });
}

/**
 * Writes DIR/SHA256SUMS in the format of sha256sum.
 * @param {string} dir
 * @param {{ name: string, sha256: string }[]} packages
 */
export function writeChecksums(dir, packages) {
  const lines = [...packages].sort((a, b) => (a.name < b.name ? -1 : 1)).map(item => `${item.sha256}  ${item.name}\n`);
  writeFileSync(join(dir, CHECKSUMS), lines.join(''));
}

/**
 * @param {string[]} argv
 * @param {string} cwd
 */
export function main(argv, cwd) {
  const [command, ...rest] = argv;
  const options = {
    format: { type: 'string' }, version: { type: 'string' }, file: { type: 'string' }, dir: { type: 'string' },
    revision: { type: 'string' }, 'run-id': { type: 'string' },
  };
  const { values } = parseArgs({ args: rest, options, strict: true });
  const { format, version, file, dir, revision } = values;
  const runId = values['run-id'];
  if (command === 'record' && format && version && file && revision && runId) {
    process.stdout.write(`${JSON.stringify(record({ format, version, file, revision, runId, cwd }), null, 2)}\n`);
  } else if (command === 'verify' && dir && version && revision && runId) {
    const packages = verify({ dir, version, revision, runId, cwd });
    writeChecksums(dir, packages);
    process.stderr.write(`Verified ${packages.map(item => item.name).join(', ')} from ${revision} in run ${runId}\n`);
  } else {
    const error = new Error('usage: packages.mjs record --format F --version V --file P --revision R --run-id ID | verify --dir D --version V --revision R --run-id ID');
    error.code = 'USAGE';
    throw error;
  }
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  try {
    main(process.argv.slice(2), process.cwd());
  } catch (error) {
    const usage = error?.code === 'USAGE' || error?.code === 'ERR_PARSE_ARGS_UNKNOWN_OPTION' || error?.code === 'ERR_PARSE_ARGS_INVALID_OPTION_VALUE';
    process.stderr.write(`${usage ? '' : 'error: '}${error instanceof Error ? error.message : String(error)}\n`);
    process.exitCode = usage ? 2 : 1;
  }
}
