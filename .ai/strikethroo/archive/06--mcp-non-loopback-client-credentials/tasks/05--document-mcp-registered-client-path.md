---
id: 5
group: "docs"
dependencies: [2]
status: "completed"
created: 2026-12-06
skills:
  - technical-writing
complexity_score: 3
---
# Document the MCP loopback rule and the registered-client path

## Objective
Update the API docs so they explain why the Approve flow is loopback-only and how a registered client uses MCP on any address.

## Skills Required
Technical writing (plain English, short sentences).

## Acceptance Criteria
- [x] `docs/api/README.md`: "Connect a local MCP client" step 2 and "MCP transport and authorization" state that the Approve flow works only on loopback addresses and why (any network peer could start the flow, and the prompt cannot show who asked). They add the registered-client path: `POST /oauth/token`, `grant_type=client_credentials`, HTTP Basic auth, `resource=<origin>/mcp`, scope from the stored notebook grant, no prompt, token valid only on `/mcp`, and plain REST tokens are not accepted on `/mcp`. The REST authentication section (~67-71) describes the optional `resource` field and `invalid_target`.
- [x] `docs/api/connect-mcp.md`: a `client_credentials` example (curl to get the token, then a `server/discover` POST to `/mcp`) next to the current authorization code example. It says many desktop MCP clients support only authorization code, and that whether the MCP spec defines `client_credentials` was not checked.
- [x] `docs/api/connection-setup.md`: the LAN/tailnet section links to the registered-client MCP path.
- [x] `docs/api/openapi.yaml`: the `/oauth/token` form has an optional `resource` (uri) field and the 400 `invalid_target` error is described.
- [x] `git grep -n "at loopback addresses" docs/` shows no unexplained occurrence.
- [x] Every request shape in the docs matches the code from tasks 1-2 (check field names, paths and status codes against `src/FaristolClientCredentials.cpp` and `src/FaristolServer.cpp`).
- [x] If the repo has a docs or OpenAPI lint (check `package.json` scripts and `packaging/ci/check.sh`), it passes.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
Markdown and OpenAPI 3 YAML. Do not edit `CHANGELOG.md`.

## Input Dependencies
Tasks 1 and 2 (final behaviour).

## Output Artifacts
Updated docs (plan success criterion 6).

## Implementation Notes
<details>

1. Follow the existing tone of each file. Use the unslop and STE100 style: short, direct sentences, no filler.
2. Use placeholders like `https://192.0.2.10:8765` (documentation range) for non-loopback examples.
3. Validate YAML: `python3 -c 'import yaml,sys; yaml.safe_load(open("docs/api/openapi.yaml"))'` (inside the `faristol-ci` image if the host lacks PyYAML).
4. Commit as `docs(api): ...` without trailers.
</details>
