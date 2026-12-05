// Tests the local semantic-release plugin, packaging/ci/semantic-release.mjs.
import assert from 'node:assert/strict';
import { describe, it } from 'node:test';
import { verifyRelease } from './semantic-release.mjs';

const logger = { log() {} };
const context = (env, dryRun = false) => ({ env, nextRelease: { version: '0.2.0' }, options: { dryRun }, logger });

describe('verifyRelease', () => {
  it('accepts the analysed version', () => {
    assert.doesNotThrow(() => verifyRelease({}, context({ FARISTOL_RELEASE_VERSION: '0.2.0' })));
  });
  it('stops a release whose version differs from the analysis', () => {
    assert.throws(() => verifyRelease({}, context({ FARISTOL_RELEASE_VERSION: '0.1.1' })), /found version 0.1.1, but semantic-release found 0.2.0/);
  });
  it('stops a release without an analysed version', () => {
    assert.throws(() => verifyRelease({}, context({})), /FARISTOL_RELEASE_VERSION is required/);
  });
  it('lets a dry run go without an analysed version', () => {
    assert.doesNotThrow(() => verifyRelease({}, context({}, true)));
  });
});
