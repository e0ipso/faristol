---
id: 2
group: "write-core"
dependencies: []
status: "completed"
created: 2026-12-07
skills:
  - cpp-qt
complexity_score: 6
complexity_notes: "One file, but it moves the REST note/notebook write and trash validation behind a new interface. Existing REST tests pin the behaviour, so the risk is contained."
---
# Split REST item and trash writes into an HTTP parse step and a transport-neutral core

## Objective
`mutateItem` and `mutateTrash` in `src/FaristolServer.cpp` become a thin HTTP adapter plus a core that takes no `QHttpServerRequest`. REST responses stay byte-for-byte the same in status, error code, message, headers and validation order. The core is callable from the `/mcp` route in task 3.

## Skills Required
C++20 / Qt 6 (QFuture, QPromise, QPointer, QJson).

## Acceptance Criteria
- [x] A core function for item writes (create/update/move of notes and notebooks) and one for trash/restore take: the `LibraryOperations` reference, the `FaristolApiAccess`, the client ID, the mutation sink, and transport-neutral inputs (item ID or none, notebook flag, the JSON field object, the idempotency key list, the condition/revision list, plus flags for HTTP-only refusals). They return `QFuture<WriteOutcome>` (or equivalent) with: HTTP status, the JSON body (error `{code,message,requestId}` or projected item), the ETag, the Location and the request ID.
- [x] The REST routes call the HTTP adapter, which converts the outcome with `apiResponse`. The validation order is unchanged: access status → item ID → content type (415) → body/fields → precondition required (428) → key/condition patterns.
- [x] Every outcome reports to the mutation sink exactly as before (same operation, item ID and outcome).
- [x] Async continuations keep their `QPointer<LibraryOperations>` guards.
- [x] `mutateAttachment` and the read routes are unchanged.
- [x] Verification: `cmake --build --preset dev && ctest --preset dev -R 'faristol.headless-api-(server|create)$'` exits 0 with no test assertion changes.

Use your internal Todo tool to track these and keep on track.

## Technical Requirements
- `src/FaristolServer.cpp` lines 143-346 (`writeFailure`, `mutateItem`) and 540-612 (`mutateTrash`).
- Do not build synthetic `QHttpServerRequest` objects.
- Keep everything in the anonymous namespace of `FaristolServer.cpp` unless task 3 needs it elsewhere (it does not: the `/mcp` route is in the same file).

## Input Dependencies
None.

## Output Artifacts
Transport-neutral write functions (suggested names `writeItem` and `writeTrash`) and an outcome struct (suggested `WriteOutcome`) that task 3 uses for MCP write tools.

## Implementation Notes
<details>
- Suggested shape:
  ```cpp
  struct WriteOutcome { HttpStatus status; QJsonObject body; QByteArray requestId; QByteArray etag; QString location; };
  struct ItemWriteInput {
      bool notebook;
      std::optional<QString> id;
      QJsonObject fields;            // parsed request body
      QList<QByteArray> keys;        // Idempotency-Key values
      QList<QByteArray> conditions;  // If-Match values
      std::optional<WriteFailure> transportFailure; // e.g. 415 from the HTTP step
      bool malformed = false;        // query string present, or the body is not a JSON object
  };
  QFuture<WriteOutcome> writeItem(LibraryOperations &, const FaristolApiAccess &, const QString &clientId, const MutationSink &, ItemWriteInput);
  ```
  The HTTP step fills the input from the request and the core performs the checks in the original order, so the 415 still comes after the status and ID checks. Equivalent designs are fine if the order and responses do not change.
- In the current `mutateItem`, `object.isEmpty()` and the field-count rule decide "invalid". Keep those rules in the core; `malformed` covers `request.url().hasQuery()`.
- In `mutateTrash`, the body is optional and only allowed for restore. Keep the "body present on trash → invalid" rule: pass `std::optional<QJsonObject>` (absent when the body was empty), and a flag for a non-JSON body or non-object JSON.
- The sink report currently happens inside `reject`/`done`/`finish`. Keep the same calls in the core.
- The HTTP adapter turns `WriteOutcome` into `apiResponse(body, requestId, status, etag, location)`.
- Read `docs/api/openapi.yaml` only if you need to confirm a status code; behaviour must not change.
- Run ctest with `LD_LIBRARY_PATH=/tmp/folio-sift-resume.DGWkTtFQ/jopl0246-sdk/root/usr/lib/x86_64-linux-gnu` exported; without it the test binaries cannot load libQt6WebSockets/libQt6HttpServer.
- Build environment: the host has no system Qt6HttpServer. `build/dev` is already configured with the local SDK cache arguments. Do not reconfigure or delete `build/dev`. Wrap every build and ctest command in `flock /home/e0ipso/.t3/worktrees/faristol/t3-ad877c73-cbc399eb601addb6/build/.agent.lock <command>` because another agent may build in parallel. If a compile error comes from a file you did not touch, another agent is editing it: wait a minute and retry.
- Run only the suites named above. Run `clang-format -i src/FaristolServer.cpp`. Do not commit.
</details>
