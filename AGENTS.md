# Faristol

The release requirements are in PRD.md. The interactive designs are in docs/design.
Build and test the desktop app with the CMake dev preset described in README.md.
Keep UI colors, focus indicators, icons, and sizing tied to the active KDE theme.
On macOS, icon and style code uses the bundled Breeze icons and Fusion instead; the macOS CI job builds with KDE Craft.
Add every new CI job to the needs list of the ci-ok job in .github/workflows/ci.yml. ci-ok is the only check that the main ruleset requires.
Use a disposable Joplin profile or a loopback fixture for integration tests.
Server-source tests use the loopback fake Joplin Server in tests/joplinserverfixture.h.
Faristol is only an HTTP client of Joplin Server. Do not copy Joplin Server code.
Write Conventional Commits without co-author trailers, AI attribution, or Sift ticket IDs.

<!-- >>> kenkeep:kk-index >>> -->
You are required to load [.ai/kenkeep/ENTRY.md](.ai/kenkeep/ENTRY.md), the small curated entry catalog for this repo. Enter there and descend using progressive disclosure principles.

> kenkeep navigation: the injected body above is the root index node, the top-level catalog of branches and root-level leaves. Do not expect the whole knowledge base here; descend on demand. Read the root index node, pick one or more branches whose intent and tags match your task (several branches can be relevant), and read those branch `index.md` nodes. Descend further only where the task needs it, opening only the leaves you have confirmed are relevant. Follow each leaf's `relates_to` and `depends_on` cross edges to reach related leaves in other branches. You decide how deep to go per branch.
<!-- <<< kenkeep:kk-index <<< -->
