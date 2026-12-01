#!/bin/sh
# Run through npm run tools:init, which puts the pinned CLIs on PATH.
set -eu
kenkeep init --harnesses codex
if [ ! -f .ai/strikethroo/config/config.yaml ]; then
    strikethroo init --harnesses codex --ignore
fi
.agents/skills/sift-init/scripts/sift-init.sh --root "$PWD" --prefix JOPL \
    --milestone backlog --worktree-command 'npm ci --no-audit --no-fund'
