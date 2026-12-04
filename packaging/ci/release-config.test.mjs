// Tests the release configuration: .releaserc.json and the release jobs of the CI workflow.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { describe, it } from 'node:test';
import yaml from 'js-yaml';

const read = path => readFileSync(new URL(`../../${path}`, import.meta.url), 'utf8');
const config = JSON.parse(read('.releaserc.json'));
const workflow = yaml.load(read('.github/workflows/ci.yml'));
const plugin = name => config.plugins.map(entry => [].concat(entry)).find(([id]) => id === name);
const MAIN_PUSH = "github.event_name == 'push' && github.ref == 'refs/heads/main'";

describe('.releaserc.json', () => {
  it('releases main with vX.Y.Z tags', () => {
    assert.deepEqual(config.branches, ['main']);
    assert.equal(config.tagFormat, 'v${version}');
  });
  it('runs the plugins in order', () => {
    assert.deepEqual(config.plugins.map(entry => [].concat(entry)[0]), [
      '@semantic-release/commit-analyzer', '@semantic-release/release-notes-generator', '@semantic-release/changelog',
      '@semantic-release/npm', './packaging/ci/semantic-release.mjs', '@semantic-release/git', '@semantic-release/github',
    ]);
  });
  it('does not publish to npm', () => {
    assert.equal(plugin('@semantic-release/npm')[1].npmPublish, false);
  });
  it('commits the changelog and the version as chore(release) without running CI', () => {
    const [, git] = plugin('@semantic-release/git');
    assert.deepEqual(git.assets, ['CHANGELOG.md', 'package.json', 'package-lock.json']);
    assert.equal(git.message, 'chore(release): ${nextRelease.version} [skip ci]');
  });
  it('publishes the three labeled packages and checksums without posting comments or applying PR labels', () => {
    const [, github] = plugin('@semantic-release/github');
    assert.deepEqual(github.assets, [
      { path: 'out/release/*.deb', label: 'Joplin Folio DEB for Kubuntu 26.04 (amd64)' },
      { path: 'out/release/*.rpm', label: 'Joplin Folio RPM for Fedora 44 (x86_64)' },
      { path: 'out/release/*.pkg.tar.zst', label: 'Joplin Folio package for Arch Linux (x86_64)' },
      { path: 'out/release/SHA256SUMS', label: 'SHA-256 checksums' },
    ]);
    assert.equal(github.successComment, false);
    assert.equal(github.failComment, false);
    assert.equal(github.releasedLabels, false);
  });
});

describe('CI release jobs', () => {
  const { jobs } = workflow;
  it('gives write access to the release job only', () => {
    for (const [name, job] of Object.entries(jobs)) {
      const writes = Object.entries(job.permissions ?? {}).filter(([, access]) => access === 'write');
      assert.deepEqual(writes, name === 'release' ? [['contents', 'write']] : [], `job ${name}`);
    }
  });
  it('runs semantic-release only in the release job', () => {
    for (const [name, job] of Object.entries(jobs)) {
      const runs = (job.steps ?? []).some(step => /semantic-release(?!\/)/.test(step.run ?? '') && !/next-release/.test(step.run ?? ''));
      assert.equal(runs, name === 'release', `job ${name}`);
    }
  });
  it('analyses main pushes only, without write access', () => {
    assert.equal(jobs['analyze-release'].if, MAIN_PUSH);
    assert.deepEqual(jobs['analyze-release'].permissions, { contents: 'read' });
  });
  it('releases selected main pushes after every test job and a successful package matrix', () => {
    const { release } = jobs;
    assert.equal(release.if, `${MAIN_PUSH} && needs.select.outputs.publish == 'true' && needs.package.result == 'success'`);
    const testJobs = Object.keys(jobs).filter(name => !['analyze-release', 'release'].includes(name));
    assert.deepEqual([...release.needs].sort(), testJobs.sort());
    assert.deepEqual(release.concurrency, { group: 'release', 'cancel-in-progress': false });
    assert.equal(release.steps.find(step => step.name === 'Release').env.FOLIO_RELEASE_VERSION,
      '${{ needs.select.outputs.version }}');
  });
  it('checks out without persisted credentials', () => {
    for (const job of Object.values(jobs)) {
      for (const step of job.steps ?? []) {
        if (String(step.uses ?? '').startsWith('actions/checkout@')) assert.equal(step.with['persist-credentials'], false);
      }
    }
  });
});
