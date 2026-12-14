// Tests the release configuration: .releaserc.json and the release jobs of the CI workflow.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { describe, it } from 'node:test';
import yaml from 'js-yaml';
import { dmgIdentity } from './packages.mjs';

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
  it('publishes the labeled packages, the Flatpak bundle, the disk image and checksums without posting comments or applying PR labels', () => {
    const [, github] = plugin('@semantic-release/github');
    assert.deepEqual(github.assets, [
      { path: 'out/release/*.deb', label: 'Faristol DEB for Kubuntu 26.04 (amd64)' },
      { path: 'out/release/*.rpm', label: 'Faristol RPM for Fedora 44 (x86_64)' },
      { path: 'out/release/*.pkg.tar.zst', label: 'Faristol package for Arch Linux (x86_64)' },
      { path: 'out/release/*.flatpak', label: 'Faristol Flatpak for KDE Plasma (x86_64)' },
      { path: 'out/release/*.dmg', label: dmgIdentity('1.0.0').label },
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
  it('releases selected main pushes after every test job, a successful package matrix, Flatpak job and macOS job', () => {
    const { release } = jobs;
    assert.equal(release.if, `${MAIN_PUSH} && needs.select.outputs.publish == 'true' && needs.package.result == 'success'`
      + " && needs.flatpak.result == 'success' && needs.macos.result == 'success'");
    const testJobs = Object.keys(jobs).filter(name => !['analyze-release', 'release', 'ci-ok'].includes(name));
    assert.deepEqual([...release.needs].sort(), testJobs.sort());
    assert.deepEqual(release.concurrency, { group: 'release', 'cancel-in-progress': false });
    assert.equal(release.steps.find(step => step.name === 'Release').env.FARISTOL_RELEASE_VERSION,
      '${{ needs.select.outputs.version }}');
  });
  it('gates merges on every job except the release, even when one fails', () => {
    const gate = jobs['ci-ok'];
    assert.equal(gate.if, 'always()');
    const gated = Object.keys(jobs).filter(name => !['ci-ok', 'release'].includes(name));
    assert.deepEqual([...gate.needs].sort(), gated.sort());
    assert.equal(gate.steps.at(-1).if, "contains(needs.*.result, 'failure') || contains(needs.*.result, 'cancelled')");
  });
  it('builds the Flatpak in a digest-pinned privileged container and hands it to the release', () => {
    const { flatpak } = jobs;
    assert.equal(flatpak.needs, 'select');
    for (const name of ['package', 'flatpak']) {
      assert.equal(jobs[name].if, "!cancelled() && needs.select.result == 'success'", `job ${name} runs on pull requests`);
    }
    assert.match(flatpak.container.image, /^ghcr\.io\/flathub-infra\/flatpak-github-actions:kde-6\.11@sha256:[0-9a-f]{64}$/);
    assert.equal(flatpak.container.options, '--privileged');
    const upload = flatpak.steps.find(step => String(step.uses ?? '').startsWith('actions/upload-artifact@'));
    assert.equal(upload.if, "needs.select.outputs.publish == 'true'");
    assert.equal(upload.with.name, 'faristol-release-flatpak');
    const download = jobs.release.steps.find(step => String(step.uses ?? '').startsWith('actions/download-artifact@'));
    assert.equal(download.with.pattern, 'faristol-release-*');
  });
  it('builds the disk image on macOS with a cached Craft root and hands it to the release', () => {
    const { macos } = jobs;
    assert.equal(macos['runs-on'], 'macos-latest');
    assert.equal(macos.needs, 'select');
    assert.equal(macos.if, "!cancelled() && needs.select.result == 'success'", 'job macos runs on pull requests');
    const uses = prefix => macos.steps.filter(step => String(step.uses ?? '').startsWith(prefix));
    const [restore] = uses('actions/cache/restore@');
    const [save] = uses('actions/cache/save@');
    assert.match(restore.with.key, /^craft-macos-arm64-\$\{\{ hashFiles\('packaging\/macos\/CraftSettings\.ini', 'packaging\/macos\/craft-packages\.txt'/);
    assert.equal(save.with.key, `\${{ steps.${restore.id}.outputs.cache-primary-key }}`);
    assert.equal(save.with.path, restore.with.path);
    // Only main pushes save it; pull requests read main's copy instead of each storing one.
    assert.equal(save.if, `steps.${restore.id}.outputs.cache-hit != 'true' && github.event_name == 'push'`);
    // The Craft root is saved right after Craft is set up, so a failed build still keeps a cold setup.
    const index = step => macos.steps.indexOf(step);
    assert.equal(index(save), index(macos.steps.find(step => /packaging\/macos\/craft\.sh/.test(step.run ?? ''))) + 1);
    assert.ok(macos.steps.some(step => /packaging\/macos\/ci-build\.sh/.test(step.run ?? '')));
    // Only main pushes use the signing environment; it allows main only, so pull requests cannot.
    assert.equal(macos.environment, "${{ github.event_name == 'push' && 'macos-signing' || '' }}");
    for (const [name, job] of Object.entries(jobs)) {
      if (name !== 'macos') {
        assert.equal(job.environment, undefined, `job ${name} uses an environment`);
        assert.doesNotMatch(JSON.stringify(job), /(secrets|vars)\.APPLE_/, `job ${name} reads an Apple value`);
      }
    }
    // The Apple values reach the disk image step only, and main pushes require them.
    const dmg = macos.steps.find(step => /packaging\/macos\/make-dmg\.sh/.test(step.run ?? ''));
    for (const step of macos.steps) {
      const apple = Object.values(step.env ?? {}).filter(value => /(secrets|vars)\.APPLE_/.test(value));
      assert.equal(apple.length, step === dmg ? 6 : 0, step.name ?? step.uses);
    }
    const publicValues = ['APPLE_SIGNING_IDENTITY', 'APPLE_TEAM_ID'];
    for (const [name, value] of Object.entries(dmg.env).filter(([name]) => name.startsWith('APPLE_'))) {
      const source = publicValues.includes(name) ? 'vars' : 'secrets';
      assert.equal(value, `\${{ ${source}.${name} }}`, name);
    }
    assert.equal(dmg.env.REQUIRE_SIGNING, "${{ github.event_name == 'push' && '--require-signing' || '' }}");
    assert.match(dmg.run, /\$\{REQUIRE_SIGNING:\+"\$REQUIRE_SIGNING"\}$/);
    const record = macos.steps.find(step => /packages\.mjs record --format dmg/.test(step.run ?? ''));
    assert.equal(record.if, "needs.select.outputs.publish == 'true'");
    const release = uses('actions/upload-artifact@').find(step => step.with.name === 'faristol-release-dmg');
    assert.equal(release.if, "needs.select.outputs.publish == 'true'");
  });
  it('checks out without persisted credentials', () => {
    for (const job of Object.values(jobs)) {
      for (const step of job.steps ?? []) {
        if (String(step.uses ?? '').startsWith('actions/checkout@')) assert.equal(step.with['persist-credentials'], false);
      }
    }
  });
});
