# Blood Chat — Phase 3

The same executable serves three roles. `blood-chat` opens the desktop;
`blood-chat --daemon` runs the headless owner; `blood-chat --stop` requests
shutdown after a version handshake, trying prior protocol versions so an
older long-lived daemon can still be stopped. Quit desktops before stopping
for maintenance: an open desktop will start a replacement. `scripts/run.sh`
stops the desktop, builds and relaunches the app. `scripts/restart-daemon.sh`
stops the daemon and waits for it to exit, falling back to a signal if the
handshake does not complete.

`main.blood` dispatches before opening a window or installing desktop providers.
`daemon.blood` owns the 50 ms domain tick, IRC logging, writer, metadata,
eight image fetchers and auth worker. The daemon stays alive with zero clients.
It binds after acquiring a nonblocking lifetime lock on the sibling sentinel,
removing stale sockets only under that lock. Competing starts exit successfully.
Stop closes clients, flushes persistence and joins workers; blocking upstream
requests can delay exit. A crash releases the kernel lock.

`client.blood` runs discovery, I/O, JSON and asset decoding on a background
task. Because the pinned process provider cannot be called in a fork, the
desktop loop services launch requests using `self_path()` and detached
`--daemon` with null stdio. It reaps only that PID with `waitpid(WNOHANG)`.
Reconnect delays double from 100 ms to 2 s; spawn attempts are at least 5 s
apart. If a daemon rejects the handshake (an old build still owns the socket),
the worker asks prior protocol versions to stop and launches a replacement. `desktop_link.blood` drains a mailbox on ticks and passes commands back
after updates and effects. While disconnected, the desktop shows connection
status and blocks shared edits. A broken connection discards outstanding
commands, sender state, old rows, metadata and pending notifications. Drafts
survive. No send is retried across a disconnect: delivery may be uncertain.

`routing.blood` and `adapter.blood` connect the headless reducer and workers
to per-connection feeds. `projection.blood` applies events. The in-process
pump remains for domain and desktop tests. Draw code stays read-only.

## Transport and trust

`ipc.blood` frames UTF-8 JSON with one LF per record. The socket is
`~/.local/share/blood-chat/run/chat` (0600); long paths use
`/tmp/blood-chat-<uid>/chat`. The directory must be owned by the effective
user, mode 0700 and not a symlink. Both ends verify `std.sys.Unix.peer`.
Every same-UID process is trusted for account management, sends and shutdown.
Do not expose this interface to a browser, LAN or untrusted plugins.

The daemon services up to 16 nonblocking peers. Partial reads retain the
unscanned suffix; partial writes retain an offset. Limits: 64 KiB command,
4 MiB event, 16 MiB pending wire output per peer, 4,096 entries and 16 MiB
charged per desktop mailbox direction (including decoded pixels). A bad
frame receives a generic error and closes. Overflow or stalled writes drop
the connection. Handshake inactivity times out after 5 s, incomplete records
and stalled writes after 10 s, established read inactivity after 30 s.
`Ping`/`Pong` run every 5 s. EOF, timeout and explicit close release watches,
image interests and interactive login ownership. After each global snapshot,
the desktop watches the daemon's current membership. A new connection starts
a new sequence epoch. Within an epoch a gap requests channel replay.

## Storage and images

`persistence.blood` creates `~/.config/blood-chat/daemon.json` only when
absent. It imports normalized legacy channels, up to two valid panes per tab
and shared highlight/ignore rules. An empty legacy layout defaults to xqc.
Thereafter even an empty saved membership wins over stale tabs. Invalid
daemon or account JSON stops startup to avoid overwriting it. The daemon
atomically writes both daemon.json and account.json at 0600. The desktop
atomically saves presentation settings and tab/pane layout, leaving legacy
rule and membership arrays empty. Settings export includes current rules;
import sends `SetRules`. `Rules` synchronizes clients.

`assets.blood` stores original encoded images in a 128-slot ring in the
private runtime directory, up to 2,000,000 payload bytes per slot. Atomic
0600 replacement, a generation header and a size check prevent reuse of an
overwritten slot. The daemon coalesces fetches and sends `Asset { key, serial,
size }` only to requesters. Clients derive the slot locally, decode at most
1,048,576 pixels per frame and 8 MiB per animation (up to 32 GIF frames),
and use existing texture uploads and timing. Stale or invalid files become
`ImageFailed`. `Image` is local only. Original encoded images also persist in `data_dir/image-cache` keyed by sha256(URL) with ETag/Last-Modified and Cache-Control max-age metadata; fresh entries serve immediately from disk, and stale entries revalidate in the background with conditional requests.


## Protocol v4

`src/protocol.blood` defines two `@derive(std.Json)` enums. The wire uses Blood’s derived JSON encoding. `std.json.encode` and
`std.json.decode<ClientCommand>` / `std.json.decode<ServerEvent>` are exercised
by `src/protocol_tests.blood`. The connection supplies its own identity.

| Client command | Server events and semantics |
| --- | --- |
| `Hello { version: 4 }` | `Welcome`, then a global snapshot (empty channel) containing `Status`, `ChannelsChanged`, `AccountsChanged`, known account display names and global metadata. Missing, repeated and unsupported handshakes return `Error`. |
| `Subscribe { channels }` | Adds watches and replays each requested channel, including existing watches. `SnapshotBegin` → `ChannelState` (room ID, live state, display name, newest history page, `has_older`) → `EmoteSet` / `BadgeSet` batches → `SnapshotEnd`. |
| `Watch`, `Unwatch`, `Close` | A new watch gets one snapshot. `Message`, `Live` and channel metadata follow in order. Close releases only that connection's watches and pending image interests. Account display updates and global events reach all connected clients. |
| `History { channel, before_seq, limit }` | For a watched channel, returns `HistoryPage { channel, messages, has_older }` with up to `limit` rows (clamped to 500, default 200) older than `before_seq` (exclusive). The desktop requests the next page when a pane scrolls near the top. |
| `Join`, `Leave` | Change persistent membership and broadcast `ChannelsChanged`. The desktop explicitly follows that list. Other clients can watch without persisting. |
| `Send { command_id, expected_login, channel, text }` | A nonzero ID correlates `SendQueued` or `Error`. Rejection keeps the draft. Queue acceptance says nothing about Twitch delivery. |
| `SelectAccount`, `SignOut` | `AccountsChanged` or `Removed` carries public login summaries, active login and the public app client ID. Empty active login means no sender. |
| `AuthStart`, `DeviceStart`, `SubmitToken`, `AuthCancel` | One interactive flow at a time. Only its owner receives `AuthBrowser`, `DeviceCode` or `AuthFail` prompts. Cancel and disconnect suppress late sign-in results. Successful account changes are shared. |
| `SetRules` | Replace global highlight and ignore lists. Read marks stay local. |
| `UserProfile { login, channel }` | Fetch optional Twitch profile fields, avatar image URL and statistics through Helix while signed in. Response `UserProfile` carries `profile: Option<UserProfile>`; clients ignore it when the open profile login does not match. Profile image URLs are limited to Twitch's static CDN picture paths. |
| `RequestImage { key }` | Metadata URLs and native Twitch emote keys go through shared fetch deduplication. Only requesters receive `Asset` references or `ImageFailed`. |
| `Subscribe` after a gap or `Resync` | Replace rows without replaying notifications or incrementing unread counts. Ignore duplicate sequence numbers. |

Each snapshot is enqueued synchronously before another worker event can be
reduced. A channel snapshot carries only the newest 200 rows; older retained rows are fetched page by page with `History`. Metadata is sent in
batches of up to 256 entries per provider/set. The core and each watcher store
one bounded history per channel, shared across that client's panes. A queued
snapshot temporarily holds another copy. The adapter moves events to the last
recipient and clones only for additional recipients. The wire queue is bounded as described above.

**Privacy:** `SubmitToken` is sensitive inbound data. Never log or echo commands.
The desktop clears pasted input at submission. Never serialize `DaemonState`,
`AccountEntry`, `AuthCmd`, `SendCmd` or `UiEvent` for clients. The account file
retains 0600 permissions; settings and layout retain atomic writes. The private
auth queue uses a boundary marker to distinguish startup validation from an
interactive login, and a cancellation acknowledgement before accepting a new one.

## Behavior to preserve

- The desktop follows the daemon’s persistent joins in membership and the
  channel picker, but only watches channels open in panes. `Join` persists
  until `Leave`; `Watch` and `Unwatch` affect one client. Opening a pane
  sends `Watch` lazily and closing it sends `Unwatch`, so background joined
  channels do not replay history or emote metadata on startup. IRC subscribes
  to the union. Reopening a joined channel focuses or adds a pane without
  another IRC join. Closing a tab or split leaves membership intact. Explicit
  leave drops the desktop draft, projection, matching panes and empty tabs. The
  last subscriber releases history. Late messages cannot recreate it.
- The core keeps 2,000 messages per channel. Sequence numbers start at 1, include
  notices and continue across eviction and same-process leave/rejoin. Ignored
  logins match exactly, case-insensitively, before sequencing. Mentions and
  keywords use case-insensitive substring matching. Echoes from any signed-in
  account never highlight. IRC logging remains in the worker, before filtering.
- Pause pins the last sequence while ingestion continues. Chat and actions count
  as unread offscreen or while paused; highlighted ones also increment the
  local highlight count. Notices do neither. Tab switches clear unpaused visible
  channels; resuming on the active tab clears that channel. Search, scroll,
  drafts, notifications, image demand, texture uploads and animation stay local.
- Legacy single-account files migrate on load. Fresh or interactive sign-ins
  select the sender. Revalidating another saved account preserves the current
  sender. Removing or expiring the active login selects the first remaining
  account, otherwise signs out. The core owns credentials. Only login summaries,
  active login and public app client ID reach the account projection. The
  desktop still accepts manually pasted tokens in the sign-in field.
- Previously queued sends inherited the writer's latest login. Now submit checks
  the expected identity and the writer discards stale sends and unsent retries
  on switch or sign-out. Same-login refresh keeps retries. A send already in
  progress can finish under its original login. There is no delivery receipt.

## Verification and remaining work

Run `./scripts/test.sh`, `./scripts/build-app.sh --dev`, then
`python3 scripts/test-daemon.py`. The last command uses a temporary HOME,
real subprocesses and Unix clients, and stops its own daemons. Native tests
in `ipc_tests.blood` cover lock contention, stale sockets, permissions,
fragmentation, wire privacy, auth ownership, expected sender, EOF and replay.
The platform probes also exercise detached spawn and a headless window.

- Phase 4: refine shared asset subscriptions, cache eviction/retry and
  decode scheduling. Profile large channel pages and keep replay within the
  frame or queue limit.
- Phase 5: add other client roles and narrower permissions before exposing
  any dock or overlay bridge.
- Phase 6: harden lifecycle, diagnostics and upgrade compatibility; soak
  slow readers, reconnects and live Twitch auth, sends and animation.
