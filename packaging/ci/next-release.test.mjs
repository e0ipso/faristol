// Tests packaging/ci/next-release.mjs on disposable Git repositories with Faristol's .releaserc.json.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { copyFileSync, mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { after, describe, it } from 'node:test';
import { fileURLToPath } from 'node:url';
import { analyze, analyzerConfig } from './next-release.mjs';

const root = fileURLToPath(new URL('../..', import.meta.url));
const logger = { log() {} };
const dirs = [];
after(() => dirs.forEach(dir => rmSync(dir, { recursive: true, force: true })));

/** A repository whose commits have MESSAGES, with TAG on the first one. */
function repository(messages, tag = 'v0.1.0') {
  const dir = mkdtempSync(join(tmpdir(), 'faristol-next-release-'));
  dirs.push(dir);
  const git = (...args) => execFileSync('git', args, { cwd: dir, stdio: 'pipe', env: { ...process.env,
    GIT_CONFIG_GLOBAL: '/dev/null', GIT_CONFIG_NOSYSTEM: '1', GIT_AUTHOR_NAME: 't', GIT_AUTHOR_EMAIL: 't@example.invalid',
    GIT_COMMITTER_NAME: 't', GIT_COMMITTER_EMAIL: 't@example.invalid' } }).toString();
  git('init', '--quiet', '--initial-branch=main');
  copyFileSync(join(root, '.releaserc.json'), join(dir, '.releaserc.json'));
  git('add', '.releaserc.json');
  git('commit', '--quiet', '-m', 'chore: start');
  if (tag) git('tag', tag);
  for (const message of messages) git('commit', '--quiet', '--allow-empty', '-m', message);
  return { dir, git };
}

describe('next-release', () => {
  it('reads the commit-analyzer rules from .releaserc.json', () => {
    const config = analyzerConfig(root);
    assert.equal(config.preset, 'conventionalcommits');
    assert.deepEqual(config.releaseRules.find(rule => rule.type === 'feat'), { type: 'feat', release: 'minor' });
  });

  for (const [name, messages, version] of [
    ['a feature is a minor release', ['fix: a', 'feat: b'], '0.2.0'],
    ['a fix is a patch release', ['fix: keep the query'], '0.1.1'],
    ['a refactor is a patch release', ['refactor: split the model'], '0.1.1'],
    ['a breaking change is a major release', ['feat!: drop Qt 6.5'], '1.0.0'],
    ['a breaking footer is a major release', ['fix: a\n\nBREAKING CHANGE: b'], '1.0.0'],
    ['docs only release nothing', ['docs: explain releases'], ''],
    ['ci, build, test, style and chore release nothing', ['ci: a', 'build: b', 'test: c', 'style: d', 'chore: e'], ''],
    ['the no-release scope releases nothing', ['fix(no-release): a'], ''],
    ['no commits release nothing', [], ''],
  ]) {
    it(name, async () => {
      assert.deepEqual(await analyze(repository(messages).dir, logger), { version, last: '0.1.0' });
    });
  }

  it('releases nothing without a baseline tag, rather than 1.0.0', async () => {
    assert.deepEqual(await analyze(repository(['feat: a'], '').dir, logger), { version: '', last: '' });
  });

  it('counts from the highest release tag and ignores pre-release tags', async () => {
    const { dir, git } = repository(['feat: a']);
    git('tag', 'v0.3.0');
    git('commit', '--quiet', '--allow-empty', '-m', 'fix: b');
    git('tag', 'v0.4.0-rc.1');
    git('commit', '--quiet', '--allow-empty', '-m', 'fix: c');
    assert.deepEqual(await analyze(dir, logger), { version: '0.3.1', last: '0.3.0' });
  });

  it('ignores tags that are not merged into HEAD', async () => {
    const { dir, git } = repository(['fix: a']);
    git('checkout', '--quiet', '-b', 'side');
    git('commit', '--quiet', '--allow-empty', '-m', 'feat: b');
    git('tag', 'v0.5.0');
    git('checkout', '--quiet', 'main');
    assert.deepEqual(await analyze(dir, logger), { version: '0.1.1', last: '0.1.0' });
  });
});
