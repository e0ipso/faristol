# A locked-descendant indicator for Joplin Clipper

Joplin Desktop 3.7.24 gives Clipper clients no supported way to establish
whether a notebook contains a lock-protected live note. A client with the
ID of a specific note can read its lock flag. Notebook trash needs to
account for descendants whose IDs the caller has never seen.

## What Clipper exposes

The probe reused the [Joplin 3.7.24 AppImage from the trash round trip](../api/joplin-trash-restore.md)
in a fresh Linux profile with note locking enabled and networking limited
to loopback. It created a notebook with a nested notebook, an unlocked
note in the nested notebook and a separately trashed note. It added a
second live note and encrypted it through Joplin Desktop. Clipper reads
selected only IDs, parent IDs, lock flags and trash flags. The probe
recorded assertions and removed the disposable profile afterward.

| Request | Observation |
| --- | --- |
| Paginated `GET /notes` and `GET /notes?include_deleted=1&include_conflicts=1` | Both listed the synthetic target before encryption and omitted it afterward. The trash-inclusive request still listed the earlier trash entry. |
| Paginated `GET /folders/{id}/notes` | The nested notebook's note listing omitted the locked note. The selected subtree's results matched those from before the note was created. |
| `GET /folders` and `GET /folders/{id}` | The projected notebook metadata matched the results from before the locked note was created. The folder schema has no locked-descendant field. |
| `GET /notes/{id}?fields=id,parent_id,is_locked,deleted_time` | The fixture creator's known ID returned the correct parent, `is_locked: 1` and `deleted_time: 0`. The request requires the note ID as input. |

Field selection only projects rows that the collection returns. The
lock predicate in both note listings applies independently of the trash
and conflict flags. [Data API](https://joplinapp.org/help/api/references/rest_api/) ·
[Notes route](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/services/rest/routes/notes.ts#L490-L503) ·
[Folder notes route](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/services/rest/routes/folders.ts#L27-L35)

Search is also unsuitable for establishing completeness. The probe's
title search missed the synthetic note even before encryption, so the
search comparison was inconclusive. The versioned search implementation
excludes locked notes. Tag listings cover only notes linked to a given
tag and filter locked notes. Events describe recent changes and expire.
The in-process plugin method `joplin.data.get` uses the Data API and
offers no separate subtree check. [Search implementation](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/services/search/SearchEngine.ts#L148-L161) ·
[Tag route](https://github.com/laurent22/joplin/blob/v3.7.24/packages/lib/services/rest/routes/tags.ts#L30-L44) ·
[Events documentation](https://joplinapp.org/help/api/references/rest_api/#get-events) ·
[Plugin Data API](https://joplinapp.org/api/references/plugin_api/classes/joplindata.html)

## Folio release impact

The [Folio API contract](../api/README.md#authentication-and-library-access)
requires preflight for all affected descendants. Folio currently builds its trash
plan from the flat Clipper collections, then reads and writes only the
items in that plan. It uses the same filtered collections for final
verification. Replaying the visible plan with documented per-item
Clipper `PUT` requests trashed the two notebooks and unlocked note.
The locked note kept its zero trash stamp and the earlier trash entry
retained its original stamp. The probe exercised the Clipper requests
directly. The Folio code path can confirm that partial plan, leaving a
live descendant behind without producing the required generic denial.
[Collection read](../../src/Api.cpp#L1095) · [Plan selection](../../src/LibraryTrash.cpp#L159) ·
[Per-item write](../../src/Api.cpp#L1181) · [Final verification](../../src/LibraryTrash.cpp#L424)

Restore of a Folio-owned batch has a related risk. The current planner
can treat an omitted batch member like a purged member. The journal
already has IDs for this case. A metadata-only read of those IDs can
check whether the recorded parent and trash stamp still match and
whether a member is locked. Restoring externally trashed notebooks
affects only the requested notebook under the current contract.
[Batch membership check](../../src/FolioTrashTree.cpp#L145) ·
[Restore contract](../api/README.md#trash-and-restore)

## Upstream proposal

Add an authenticated, read-only request such as
`GET /folders/{id}/locked-descendants`. Return a single Boolean
`has_locked_descendants` for the live subtree of that notebook. Include
direct notes and notes in nested live notebooks. Exclude items already
in trash and branches under a trashed notebook. Use persisted note
lock state so the result is independent of the Desktop unlock session.
Keep note IDs, paths, counts, titles, bodies and per-note lock state
out of the response.

Return an error when the requested notebook is unavailable or the
server cannot evaluate it. Folio should treat missing support, errors
and malformed responses as an unknown result and decline the affected
tree write. A positive result maps to the existing generic denial.
The Boolean describes the subtree at the time of the request. An
atomic check with mutation or a revision-bound check would be needed
to cover a concurrent Joplin lock or move between those operations.

## Release acceptance

1. In a disposable lock-enabled Joplin profile, create a writable
   parent notebook with a nested notebook, a visible live note, a
   locked live note and a note already in trash. Keep the fixture IDs
   in the test driver and take a metadata snapshot.
2. With a valid Folio subtree grant, current `If-Match` and fresh
   idempotency key, call `POST /v1/notebooks/{notebookId}/trash` for
   the parent. Expect `403 permission_denied` with no descendant
   details. Assert zero upstream mutation requests, no completed
   trash batch and identical notebook and note metadata.
3. Repeat with an equivalent unlocked subtree and a locked note
   elsewhere in the disposable library. Expect a confirmed result
   covering the selected notebook, nested notebook and live notes.
   Verify the earlier trash entry and outside note kept their state.
4. Use a loopback fixture to cover an unavailable indicator and a
   known still-trashed batch member hidden by Clipper. Expect refusal
   before any writes in both cases. A confirmed purge in the batch
   should still permit the remaining members to restore.
