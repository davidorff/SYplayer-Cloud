# SYplayer 0.2.24 — LSR external playlist bridge

## Command line

The legacy command remains supported:

```powershell
SYplayer.exe --lsr-add "D:\recordings\live video.mp4"
```

An optional stable request ID can be supplied by the caller:

```powershell
SYplayer.exe --lsr-add "D:\recordings\live video.mp4" --request-id "V190-unique-request-guid"
```

The optional ID is persisted in the per-user request cache. Reusing the same ID makes retries idempotent. Calls that omit it remain compatible, but each invocation receives a new generated ID and independent retries cannot be deduplicated.

## Single-instance behavior

- The first process acquires a per-user `QLockFile` and owns `SYplayer.Desktop.Player.v1`.
- Later invocations forward an `add` or `activate` message through `QLocalSocket`; the secondary process waits for the final response before exiting.
- The local server is created before the player window. Requests accepted during startup are processed by the Qt event loop after window initialization.
- A stale local-server endpoint is removed only after the process acquires the instance lock. A secondary process never deletes the primary endpoint or starts a second GUI instance.
- Request payloads are newline-delimited compact JSON. The server rejects payloads larger than 1 MiB.

## Response

```json
{
  "request_id": "V190-unique-request-guid",
  "result": "SUCCESS",
  "path": "D:/recordings/live video.mp4",
  "album_id": "syplayer.default.album.v1",
  "album_name": "기본"
}
```

Possible results:

- `SUCCESS` — the file path is present in the default-album model and the app saves its settings.
- `DUPLICATE_REQUEST` — this request ID was already processed.
- `FILE_NOT_FOUND` — the path does not exist.
- `INVALID_PATH` — the path is empty, a directory, unreadable, or malformed.
- `PLAYLIST_ERROR` — the default album is unavailable or its settings could not be committed.
- `INTERNAL_ERROR` — request deduplication state could not be committed or an unexpected IPC failure occurred.

The receiver handles requests on the primary GUI event loop. The forwarding client allows up to 60 seconds for the final reply so slow first-run settings/album initialization is not treated as an immediate IPC failure. During startup, connections wait in the local-server event queue until the main window has completed construction; no interim `QUEUED` response is sent. The caller receives only a final result, so `QUEUED` is never mistaken for success.

An already-listed file still returns `SUCCESS` when its requested path is valid and present in the default album and the settings commit succeeds.

## Diagnostics

`external-ipc.log` is written under `QStandardPaths::AppLocalDataLocation` (normally `%LOCALAPPDATA%\SYplayer\SYplayer\external-ipc.log` on Windows). Each line is a JSON object containing a local timestamp, event name and applicable fields. The log rotates at approximately 5 MiB to `external-ipc.log.1`.

Events include process/command startup, lock role, local-server startup, forwarding connection/write/timeout, request type and ID, requested path, path validation results, duplicate detection, selected target album and final result. Paths are intentionally recorded for troubleshooting; the log does not include credentials or authorization tokens. Review paths before sending the log to another party.

## Important closed-app behavior

When SYplayer is not running and is launched directly with `--lsr-add`, that primary process writes the JSON result to stdout and then remains open as the player GUI. LSR V190 must be checked to confirm it captures this startup stdout result. When SYplayer is already running, the secondary process exits after receiving the result normally.

## Verification limits

The source includes static checks, but a passing Windows build only proves compilation and package assembly. Actual LSR V190 behavior, multi-request races, closed-app stdout observation, Unicode/UNC/NAS paths and GUI behavior still require a real Windows integration test.
