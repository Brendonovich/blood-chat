# Blood Chat — agent notes

Native Twitch chat client written in Blood (pre-alpha language; compiler pinned to 0.0.26).

## Build & test

- Toolchain lives in `.toolchain/` (gitignored). From a fresh clone: `./scripts/bootstrap.sh` installs Blood 0.0.26 into `.toolchain/bin/` with its `std-store` beside it and guides in `.toolchain/share/blood/`.
- `./scripts/test.sh` runs `blood check` + all tests (28 at v0.1).
- `./scripts/build-app.sh` builds `.build/Blood Chat.app` (ad-hoc signed, for local use).
- `./scripts/run.sh` rebuilds and launches the app (replaces a running instance).
- The app must be launched from the `.app` bundle for native focus, notifications, and file dialogs: `open ".build/Blood Chat.app"`.
- Source-of-truth API docs: `.toolchain/share/blood/guide/` and `.toolchain/share/blood/skill/` (`blood guide ui`, `blood guide std`).

## Layout

- `src/model.blood` — pure JSON settings/layout/account structs, IRC line/tag parser, Twitch emote ranges/tokenizer, BTTV/FFZ/7TV JSON parsers. Tests in `src/model_tests.blood`.
- `src/state.blood` — `AppState`, tabs/panes/channels/messages, emote/image caches, unread/highlight/ignore logic, drafts, search hits. Tests in `src/state_tests.blood`.
- `src/msg.blood` — the `Msg` enum and field/setting index constants shared by UI and update.
- `src/ui.blood` — every draw function: title strip, top tab bar, panes (horizontal, or stacked vertically under ~540 px), message layout (segment wrapping with inline emotes), thin composer, responsive modals (settings, account, search, channel picker with join field, emote picker), toast. Draw code is read-only on `AppState`.
- `src/worker.blood` — background threads and queues: IRC reader (`irc_worker`/`irc_run`), authenticated short-session writer (`writer_worker`), emote metadata (`meta_worker`), image fetch/decode (`image_worker` x2), auth (`auth_worker`). Tests in `src/auth_tests.blood` use `http.Client.Stub`.
- `src/main.blood` — persistence, event application, `update`, effects (`process_uploads`, `run_effects`), worker wiring in `main`. Tests in `src/update_tests.blood`.
- `src/irc_tls.blood` + `libs/irc_tls/` — FFI for blocking TLS 1.2 IRC sockets. macOS uses SecureTransport (`tls_mac.c`); Linux/Windows are stubs until a native TLS 1.2 shim is added.
- `resources/Info.plist` — app bundle metadata.

## Invariants / gotchas

- Twitch IRC endpoints on 6697/443 currently negotiate TLS 1.2 only. Blood's pure TLS (`pkg/tls`) is TLS 1.3-only, so IRC goes through the small SecureTransport shim. Do not move IRC back to `tls.io` without checking Twitch's TLS 1.3 support.
- The `ui` runner callback types cannot write `needs`; therefore `update` touches only shared queues, and side effects needing services (image upload, notifications, open URL, save/open dialogs, disk writes) are queued in `AppState.pending_*` and handled by `main` after `Runner.next`.
- Modals must use the overlay + `center`/`middle` spacer layout from `kit.dialog`; focus ids are `root -> modal -> center -> middle -> card -> <field>`.
- Avoid `std.text.push_byte` on untrusted bytes; use `std.bytes.Bytes` + `to_str` for IRC tag unescaping.
- Chat rows are laid out by hand in `draw_message`: pieces → greedy wraps → `Seg` lines, with emote images at 26 pt. Keep row keys indexed (`col_ix` by message seq, `row_ix` by line, `col_ix` by segment).
- No sidebar: channels are managed through the top `+` picker (join field + joined channels). Tabs live in the top-level 36 pt title strip inline with the macOS traffic lights; keep the left ~92 pt clear for the lights and don't put tabs inside the content panel.
- Window default is 520×860 (thin portrait); modals use `card_w`/`card_h` to fit narrow windows and settings/emote/picker layouts have narrow-width branches.
- Keep panes/chat on `Fill` sizing inside the panel (top bar and composer are fixed-height). Live window resize only relayouts the existing declaration; fixed viewport-derived heights make the window appear frozen while dragging.
- Settings/layout JSON are written atomically; `account.json` is written with mode 0600. Keep it that way.
- One `main` symbol per package: ad-hoc probes must use a sub-namespace (e.g. `namespace blood_chat.probe`) with `pub fn main()` and be run by full symbol (`blood run blood_chat.probe.main`).