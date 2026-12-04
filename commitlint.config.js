// Commit messages follow Conventional Commits; semantic-release reads them to pick versions.
// The husky commit-msg hook and CI lint each commit with this configuration.
const { default: isIgnored } = require('@commitlint/is-ignored');

const aiTools = [
  'aider', 'amp', 'anthropic', 'chatgpt', 'claude', 'codex', 'copilot',
  'cursor', 'devin', 'gemini', 'jules', 'openai', 'opencode', 'qwen', 'windsurf',
].join('|');
const tool = `(?<![\\p{L}\\p{N}])(?:${aiTools})(?![\\p{L}\\p{N}])`;

const attributionPatterns = [
  /^Co-authored-by:/im,
  new RegExp(`^(?:Assisted-by|Generated-by|Made-with|Signed-off-by):.*${tool}`, 'imu'),
  new RegExp(`^${tool}-[\\w-]+:`, 'imu'),
  new RegExp(`^[\\t ]*(?:🤖[\\t ]*|[-*>][\\t ]+)*(?:\\*{1,2}|_{1,2})?`
    + `(?:Generated|Made) (?:with|by|using)\\b[^\\r\\n]*${tool}`, 'imu'),
];
const ticketId = /\bJOPL-\d+\b/i;
const hasAttribution = message => attributionPatterns.some(pattern => pattern.test(message));

// Keep commitlint's conventional-rule exemptions for Git-generated subjects
// only after checking the whole message against the repository's policy.
const ignoreCleanDefaults = message =>
  !hasAttribution(message) && !ticketId.test(message) && isIgnored(message.split(/\r?\n/, 1)[0]);

module.exports = {
  extends: ['@commitlint/config-conventional'],
  defaultIgnores: false,
  ignores: [ignoreCleanDefaults],
  plugins: [{
    rules: {
      'no-ai-generated': ({ raw }) => [
        !hasAttribution(raw),
        'Remove co-author trailers and AI attribution from the commit message.',
      ],
      'no-ticket-references': ({ raw }) => [
        !ticketId.test(raw),
        'Record ticket IDs in Sift instead of the commit message.',
      ],
    },
  }],
  rules: {
    'no-ai-generated': [2, 'always'],
    'no-ticket-references': [2, 'always'],
  },
};
