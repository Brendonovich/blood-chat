# Blood Chat

A native Twitch chat client written in [Blood](../../anomalyco/blood). **v0.1** is the "delightful core": anonymous multi-channel chat with real emotes, a proper composer, personal highlights, local history, and optional Twitch sign-in for sending. The interface follows Anomaly's OpenCode/Hex design language — a raised #161616 content panel on a deep #080808 shell, hairline borders, compact ember brand accents and small radii — inside a sidebar-free, top-tab layout built for thin vertical windows as well as wide ones. The window opens at a portrait 520×860 and stays usable down to phone-like widths; split panes stack vertically when narrow.

![Blood Chat screenshot](docs/screenshot.png)

## What works in v0.1

- **Read chat anonymously** over Twitch IRC (TLS 1.2 via a small SecureTransport shim). No account needed to lurk.
- **Top tabs and two-pane splits** with a minimal icon-only header (search, account, settings), saved window layout, and drafts per channel. The **+** button opens the channel picker where you can join a channel or open an existing one in a new tab/split; on narrow windows split panes stack vertically.
- **Emotes**: native Twitch emotes (from IRC emote ranges) plus **BetterTTV**, **FrankerFaceZ** and **7TV** channel + global emotes. Animated GIF emotes play (up to 32 frames at 20 Hz); static PNG/WebP decode too. Images load lazily on demand and are cached per URL.
- **Message rendering**: display names coloured from Twitch tags (or a stable fallback palette), compact badge pills (broadcaster, mod, VIP, sub, prime, bits, …), timestamps, `/me` actions, ban/timeout lines, sub/raid/usernotice system lines, wrapped text with inline emote images.
- **Composer**: rich single-line field with undo/redo, selection and clipboard; Enter sends; **Tab** completes emote codes and `:emoji` shortcodes; **Up/Down** walks send history; the smiley button opens an emote picker (emoji + channel/global emotes) that inserts at the caret; Twitch slash commands (`/me`, `/ban`, …) pass through as message text.
- **Highlights & notifications**: mention of your login and any configured keywords highlight the row, tint it, and (when Desktop notifications are on) raise a native notification. Ignored logins are hidden.
- **Pause**: pause a pane to freeze its tail while messages keep arriving; resume to snap back to live.
- **Search**: full-session search across all joined channels (`⌘F` or Search) with clickable results that jump to that channel and pause at the message.
- **Local logs**: every non-filtered PRIVMSG is appended to `~/.local/share/blood-chat/logs/<channel>.log` with date, time, author and text.
- **Settings**: timestamps, notifications, twitch/BTTV/FFZ/7TV toggles, chat font size (11–16 pt), highlight keywords, ignore list. Saved automatically to JSON with atomic writes. Export/Import buttons use native save/open panels.
- **Account**: sign in with Twitch using the **Device Code flow** (enter your app's client ID, get a code, browser opens `twitch.tv/activate`), or paste an access token with `chat:read` + `chat:edit`. Tokens are stored in `~/.config/blood-chat/account.json` with `0600` permissions, and validated with `/oauth2/validate` before use. Sign out clears the stored account.
- **macOS app bundle** with a native window, keyboard shortcuts (`⌘F` search, `⌘,` settings, `⌘⇧E` emote picker, `Esc` closes overlays).

## What is deliberately not in v0.1

- Pop-out chat windows (tabs + two-pane splits are in).
- Reply threads, Twitch-native polls/predictions/channel-point interactions, viewer lists, whispers, AutoMod, mod view/actions beyond what Twitch does with slash commands.
- Audio highlight sounds (notifications use the system notification path).
- Hover-to-pause (pause is a button; search results jump into paused panes).
- Linux / Windows IRC: `libs/irc_tls/tls_stub.c` returns an error, so the app cannot join Twitch there yet. Providers/auth/image decoding are portable Blood and will work once a native TLS 1.2 shim (or Twitch TLS 1.3 support) exists.
- Plugins / extension runtime.
- Channel browser: you add channels by login from the **+** picker (the default layout starts with `#xqc + #forsen`).

## Run it

Requirements: **macOS 15+ on Apple Silicon**, Xcode Command Line Tools (Clang), and the pinned **Blood 0.0.26** toolchain.

```sh
./scripts/bootstrap.sh          # installs Blood 0.0.26 into .toolchain/
./scripts/test.sh               # blood check + 28 tests
./scripts/run.sh                # build .build/Blood Chat.app and launch it
```

For a quick non-bundled run: `.toolchain/bin/blood run blood_chat.main` (the bundled app is recommended for focus, notifications and file dialogs).

### Sending messages (optional)

1. Create a Twitch application in the [Twitch developer console](https://dev.twitch.tv/console/apps) as a **public** client.
2. Open **Sign in** in Blood Chat, paste the app's **client ID** (or export `BLOOD_CHAT_CLIENT_ID` before launching) and click **Sign in with Twitch**. A browser opens Twitch's activation page; enter the code shown in the app. The requested scopes are `chat:read` and `chat:edit`.
3. Alternatively paste a user access token with those scopes and click **Use token**.

Reading works without any of this.

## Files

| Path | Purpose |
| --- | --- |
| `~/.config/blood-chat/settings.json` | settings (atomic writes) |
| `~/.config/blood-chat/layout.json` | joined channels, tabs, panes, active tab |
| `~/.config/blood-chat/account.json` | Twitch login/token/refresh token, mode `0600` |
| `~/.local/share/blood-chat/logs/<channel>.log` | local chat logs |

## Architecture

```text
UI thread (ui.app.Runner, 50 ms tick)
  draw_main(AppState) ── read-only view tree
  update(AppState, Msg) ── Shared<Mutex<Vec<…>>> queues only
  after each turn: process_uploads() (GPU texture upload), run_effects() (disk, notifications, dialogs)

Background worker threads
  irc_worker     blocking TLS 1.2 socket → join/read/parse lines → UiEvent::PrivMsg/SystemLine/…
  writer_worker  opens a short authenticated IRC session per user message (1.1 s minimum gap)
  meta_worker    BTTV / FFZ / 7TV metadata (global once, then per channel after ROOMSTATE)
  image_worker×2 fetch + decode PNG/GIF/WebP → frame RGBA uploads → UiEvent::Image
  auth_worker    /oauth2/validate, device-code start/poll, token exchange
```

- `src/model.blood` — pure parsers (IRC tags, emote ranges, providers) and persisted structs; 10 unit tests.
- `src/state.blood` — `AppState` and all pure state transitions (tabs, panes, unread, highlights, drafts, search, picker items); 9 unit tests.
- `src/worker.blood` — queues, workers, IRC reading, metadata/image/auth pipelines; 3 auth-worker tests use the HTTP stub.
- `src/ui.blood` — every visual; message rows are hand-laid-out `Piece → Seg lines` wraps so text, badges and inline 28 pt emote images flow together.
- `src/main.blood` — persistence, `apply_event`, `update`, side effects, worker wiring; 6 update tests.
- `src/msg.blood` — message and setting-index constants.
- `src/irc_tls.blood`, `libs/irc_tls/` — C FFI binding to macOS SecureTransport for TLS 1.2 (Twitch chat does not negotiate TLS 1.3; Blood's own TLS is TLS 1.3-only).

### Why the TLS shim?

`pkg/tls` in Blood 0.0.26 implements TLS 1.3 only. Twitch's chat endpoints (`irc.chat.twitch.tv:6697`, `irc.chat.twitch.tv:443`, `irc-ws.chat.twitch.tv:443`) still negotiate TLS 1.2, while EventSub and Helix support TLS 1.3. v0.1 uses the legacy IRC transport because it permits **anonymous read**, and bridges it with ~250 lines of SecureTransport C in `libs/irc_tls/tls_mac.c`. A future version can move to EventSub + Helix (or add an OpenSSL/Schannel shim) once authenticated-only reading is acceptable or TLS 1.3 reaches chat.

## Verification

```sh
./scripts/test.sh
# ok listed=0 picked=28 executed=… passed=28 failed=0 skipped=0 refused=0
```

Live checks performed for v0.1: anonymous join to real channels, live BTTV/FFZ/7TV metadata from Twitch channel IDs, live native + third-party emote images, message/log flow, settings/layout persistence, and modal rendering. The OAuth token/device flow is covered by tests against an HTTP stub, and the Twitch device endpoint was verified to accept the multipart request format; a live send requires your own Twitch app client ID or token and was not exercised in this environment.

## License

MIT (see `LICENSE`). Blood is pre-alpha; code is provided as-is.