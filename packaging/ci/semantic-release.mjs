/**
 * A local semantic-release plugin that stops a release whose version differs from the one the
 * CI analyze-release job computed with packaging/ci/next-release.mjs. That job's version names
 * the release in the workflow, so the two analyses must agree.
 *
 * FARISTOL_RELEASE_VERSION holds the analysed version. A real release needs it; a dry run without
 * it only logs the version.
 */

/**
 * The part of semantic-release's plugin context this plugin reads.
 * @typedef {object} Context
 * @property {Record<string, string | undefined>} env
 * @property {{ version: string }} nextRelease
 * @property {{ dryRun?: boolean }} [options]
 * @property {{ log: (...args: unknown[]) => void }} logger
 */

/**
 * semantic-release's verifyRelease step.
 * @param {object} pluginConfig
 * @param {Context} context
 */
export function verifyRelease(pluginConfig, { env, nextRelease, options, logger }) {
  const expected = env.FARISTOL_RELEASE_VERSION;
  if (!expected) {
    if (!options?.dryRun) throw new Error('FARISTOL_RELEASE_VERSION is required: releases run only from the CI release job');
    logger.log('The next release is %s', nextRelease.version);
    return;
  }
  if (expected !== nextRelease.version) {
    throw new Error(`The analyze-release job found version ${expected}, but semantic-release found ${nextRelease.version}`);
  }
  logger.log('Releasing %s, the version analyze-release found', nextRelease.version);
}
