// Commit messages follow Conventional Commits; semantic-release reads them to pick versions.
// The husky commit-msg hook and CI lint each commit with this configuration.
module.exports = {
  extends: ['@commitlint/config-conventional'],
};
