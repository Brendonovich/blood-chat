# Blood Chat — agent notes

Native Twitch chat client written in Blood (pre-alpha language; compiler + packages pinned to Blood source `8575dd9ac`, built from the v0.0.26 release seed).

## Build & test

- Toolchain lives in `.toolchain/` (gitignored). From a fresh clone: `./scripts/bootstrap.sh` downloads the v0.0.26 seed, builds Blood source `8575dd9ac` into `.toolchain/bin/` with its matching `std-store` beside it, and copies guides into `.toolchain/share/blood/`.
- `./scripts/test.sh` runs `blood check` + all tests.
- `./scripts/build-app.sh` builds `.build/Blood Chat.app` (ad-hoc signed, for local use).
- `./scripts/run.sh` rebuilds and launches the app (replaces a running desktop). `./scripts/restart-daemon.sh` stops the running daemon and waits for it to exit.
- The app must be launched from the `.app` bundle for native focus, notifications, and file dialogs: `open ".build/Blood Chat.app"`.
- Source-of-truth API docs: `.toolchain/share/blood/guide/` and `.toolchain/share/blood/skill/` (`blood guide ui`, `blood guide std`).

## Layout

- `obs/` — separate Blood workspace for the OBS dock. `./scripts/build-obs-plugin.sh` stages the shared client, runs dock tests, builds and signs the bundle and checks native frames. See `docs/obs-dock.md` for installation, daemon requirements and the independent `dock.json` layout. Keep credentials and desktop effects out of the dock.

- `src/model.blood` — pure JSON settings/layout/account structs, IRC line/tag parser, Twitch emote ranges/tokenizer, BTTV/FFZ/7TV JSON parsers. Tests in `src/model_tests.blood`.
- `src/core_state.blood` and `src/core_update.blood` — headless subscriptions, history, classification, metadata and accounts. `src/protocol.blood` defines the public command/event contract; `src/routing.blood` handles subscriptions and fan-out. `src/adapter.blood` bridges workers and the desktop; `src/projection.blood` applies server events. See `docs/chat-core.md`, `src/core_tests.blood` and `src/platform_tests.blood`.
- `src/state.blood` — desktop projection, tabs/panes, local unread counts, drafts, image uploads and search hits. Tests in `src/state_tests.blood`.
- `src/msg.blood` — the `Msg` enum and field/setting index constants shared by UI and update.
- `src/ui.blood` — every draw function: title strip, top tab bar, panes (horizontal, or stacked vertically under ~540 px), message layout (segment wrapping with inline emotes), thin composer, responsive modals (settings, account, search, channel picker with join field, emote picker), toast. Draw code is read-only on `AppState`.
- `src/worker.blood` — background threads and queues: IRC reader (`irc_worker`/`irc_run`), authenticated short-session writer (`writer_worker`), emote metadata (`meta_worker`), image fetch/decode (`image_worker` x8, priority queue for visible emotes ahead of preloads), auth (`auth_worker`). Image pipeline timings append to `~/.local/share/blood-chat/logs/images.log` (phases `ipc_send` → `request` → `cache_hit`/`fetch_start`/`fetch_end`/`cache_revalidate` → `asset_stored` → `asset_decoded` → `ui_received` → `gpu_upload`). Original encoded images persist in `~/.local/share/blood-chat/image-cache` (sha256-named `.bin` + `.meta` with URL, ETag/Last-Modified, max-age); fresh entries serve straight from disk and stale entries revalidate in the background with `If-None-Match`/`If-Modified-Since`. Tests in `src/auth_tests.blood` use `http.Client.Stub`.
- `src/main.blood` — persistence, `update` (client outbox only), effects (`process_uploads`, `run_effects`), worker wiring in `main`. Tests in `src/update_tests.blood`.
- `src/irc_tls.blood` + `libs/irc_tls/` — FFI for blocking TLS 1.2 IRC sockets. macOS uses SecureTransport (`tls_mac.c`); Linux/Windows are stubs until a native TLS 1.2 shim is added.
- `resources/Info.plist` — app bundle metadata.

## Invariants / gotchas

- Twitch IRC endpoints on 6697/443 currently negotiate TLS 1.2 only. Blood's pure TLS (`pkg/tls`) is TLS 1.3-only, so IRC goes through the small SecureTransport shim. Do not move IRC back to `tls.io` without checking Twitch's TLS 1.3 support.
- The `ui` runner callback types cannot write `needs`; therefore `update` touches only shared queues, and side effects needing services (image upload, notifications, open URL, save/open dialogs, disk writes) are queued in `AppState.pending_*` and handled by `main` after `Runner.next`.
- Modals must use the overlay + `center`/`middle` spacer layout from `kit.dialog`; focus ids are `root -> modal -> center -> middle -> card -> <field>`.
- Avoid `std.text.push_byte` on untrusted bytes; use `std.bytes.Bytes` + `to_str` for IRC tag unescaping.
- Chat rows are laid out by hand in `draw_message`: pieces → greedy wraps → `Seg` lines, with emote images at 26 pt. Explicit newlines become hard breaks (`TOK_NEWLINE`) and overlong words split by character. Keep row keys indexed (`col_ix` by message seq, `row_ix` by line, `col_ix` by segment).
- No sidebar: channels are managed through the top `+` picker (join field + joined channels). Tabs live in the top-level 36 pt title strip inline with the macOS traffic lights; keep the left ~82 pt clear for the lights and don't put tabs inside the content panel.
- Window default is 520×860 (thin portrait); modals use `card_w`/`card_h` to fit narrow windows and settings/emote/picker layouts have narrow-width branches. Main-window size/position persist in `~/.config/blood-chat/window.json` (atomic writes): load it before opening the window and pass it through `WindowSpec` (`initial_size`/`initial_origin`) so the window appears at the saved frame on the first paint instead of moving after launch. `sync_window_geometry` tracks live frame changes after `Runner.next` and flushes on quit.
- Keep panes/chat on `Fill` sizing inside the panel (top bar and composer are fixed-height). `draw_main` reads the viewport (`v.reads_viewport = true`) so every resize fully redraws and reflows message text; `libs/mac_chrome/mac_chrome.c` intercepts macOS edge-resize drags and applies `setFrame:display:` so resize steps return through the normal loop (ticks, worker events and redraws) instead of AppKit's modal live-resize loop.
- Settings/layout JSON are written atomically; `account.json` is written with mode 0600. Keep it that way.
- `DaemonState.accounts` owns Twitch credentials. Project only public account summaries into `AppState`; keep worker `UiEvent` private. Retarget the writer on sender changes and bind every queued send to its expected login.
- One `main` symbol per package: ad-hoc probes must use a sub-namespace (e.g. `namespace blood_chat.probe`) with `pub fn main()` and be run by full symbol (`blood run blood_chat.probe.main`).