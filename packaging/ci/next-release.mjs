/**
 * Prints the version the next release from HEAD gets, or nothing when there is no release.
 *
 *   node packaging/ci/next-release.mjs
 *
 * It reads the commit-analyzer rules from .releaserc.json and the Git history, so it needs
 * no token and no write access. semantic-release itself must check the push access of its
 * token even in a dry run. The release job passes this version to semantic-release, and
 * packaging/ci/semantic-release.mjs stops the release if the two disagree.
 *
 * The last release is the highest vX.Y.Z tag merged into HEAD. Without one there is no
 * release: semantic-release would start at 1.0.0, so the baseline tag v0.1.0 comes first.
 *
 * Every path is relative to the current directory, the checkout root.
 * Diagnostics go to stderr. A failed analysis exits 1.
 */
import { execFile } from 'node:child_process';
import { readFileSync } from 'node:fs';
import { join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { promisify } from 'node:util';
import { analyzeCommits } from '@semantic-release/commit-analyzer';
import semver from 'semver';

const ANALYZER = '@semantic-release/commit-analyzer';
const TAG_FORMAT = 'v${version}';

/**
 * Runs git in CWD and returns its standard output.
 * @param {string[]} args
 * @param {string} cwd
 * @returns {Promise<string>}
 */
async function git(args, cwd) {
  const { stdout } = await promisify(execFile)('git', args, { cwd, maxBuffer: 64 * 1024 * 1024 });
  return stdout;
}

/**
 * The commit-analyzer options of the semantic-release configuration in CWD.
 * @param {string} cwd
 * @returns {object}
 */
export function analyzerConfig(cwd) {
  const config = JSON.parse(readFileSync(join(cwd, '.releaserc.json'), 'utf8'));
  if (config.tagFormat !== TAG_FORMAT) throw new Error(`.releaserc.json tagFormat must be ${TAG_FORMAT}`);
  const entry = (config.plugins ?? []).find(plugin => (Array.isArray(plugin) ? plugin[0] : plugin) === ANALYZER);
  if (!entry) throw new Error(`.releaserc.json does not use ${ANALYZER}`);
  return Array.isArray(entry) ? entry[1] ?? {} : {};
}

/**
 * The highest release version tagged on HEAD's history, or '' when there is none.
 * Pre-release tags do not count, as on semantic-release's main branch.
 * @param {string} cwd
 * @returns {Promise<string>}
 */
export async function lastRelease(cwd) {
  const versions = (await git(['tag', '--merged', 'HEAD', '--list', 'v*'], cwd))
    .split('\n')
    .map(tag => tag.trim().slice(1))
    .filter(version => semver.valid(version) === version && !semver.prerelease(version));
  return versions.sort(semver.rcompare)[0] ?? '';
}

/**
 * The commits after the tag of VERSION up to HEAD, as commit-analyzer reads them.
 * @param {string} version
 * @param {string} cwd
 * @returns {Promise<{hash: string, message: string}[]>}
 */
async function commitsSince(version, cwd) {
  const log = await git(['log', '--format=%H%x1f%B%x1e', `v${version}..HEAD`], cwd);
  return log
    .split('\x1e')
    .map(record => record.replace(/^\n/, ''))
    .filter(Boolean)
    .map(record => {
      const [hash, message] = record.split('\x1f');
      return { hash, message: message.replace(/\n+$/, '') };
    });
}

/**
 * @typedef {object} Analysis
 * @property {string} version the next release version, '' for no release
 * @property {string} last the last release version, '' when there is no baseline tag
 */

/**
 * Analyses the checkout in CWD as semantic-release's commit-analyzer step would.
 * @param {string} cwd
 * @param {{ log: (...args: unknown[]) => void }} logger
 * @returns {Promise<Analysis>}
 */
export async function analyze(cwd, logger) {
  const config = analyzerConfig(cwd);
  const last = await lastRelease(cwd);
  if (!last) return { version: '', last };
  const commits = await commitsSince(last, cwd);
  const type = await analyzeCommits(config, { cwd, env: {}, commits, logger });
  return { version: type ? semver.inc(last, type) : '', last };
}

/**
 * @param {string} cwd
 * @param {NodeJS.ProcessEnv} env
 */
export async function main(cwd, env) {
  const logger = { log: (format, ...args) => process.stderr.write(`${format.replace(/%s/g, () => String(args.shift()))}\n`) };
  const { version, last } = await analyze(cwd, logger);
  if (!last) {
    const message = 'No vX.Y.Z release tag is merged into HEAD, so nothing is released. Push the baseline tag v0.1.0 first.';
    process.stderr.write(env.GITHUB_ACTIONS === 'true' ? `::warning::${message}\n` : `${message}\n`);
  }
  if (version) process.stdout.write(`${version}\n`);
}

if (process.argv[1] && fileURLToPath(import.meta.url) === process.argv[1]) {
  if (process.argv.length > 2) {
    process.stderr.write('usage: node packaging/ci/next-release.mjs\n');
    process.exitCode = 2;
  } else {
    main(process.cwd(), process.env).catch(error => {
      process.stderr.write(`error: ${error instanceof Error ? error.message : String(error)}\n`);
      process.exitCode = 1;
    });
  }
}
