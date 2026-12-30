# Blood Chat OBS dock

On Apple silicon, open **Docks → Blood Chat** in OBS Studio 32.0.4. Start the
desktop app once and sign in there. The daemon stays up after the app quits.
Alternatively, run `.build/blood-chat --daemon` with the same user account.
The dock retries when the daemon is absent. It never starts an app or daemon.
It shows the active sender and can send under that identity. Account management,
sign-in and presentation settings are desktop-only. No `account.json` access,
Twitch HTTP client, IRC worker or interactive auth flow runs in OBS.

## Build, install and remove

Use the pinned Blood compiler (`./scripts/bootstrap.sh` on a fresh clone),
CMake 3.22+, Xcode command-line tools, Python 3, Git and the Qt 6.8.3 headers
from OBS's macOS 2025-08-23 dependency SDK. Defaults:

- `BLOOD=$PWD/.toolchain/bin/blood`
- `BLOOD_SRC=$HOME/github.com/anomalyco/blood` containing commit
  `8575dd9acb021f1af55cb6f0637362e851ce24da`
- `QT_SDK=$PWD/../blood-obs/.build/qt` (prepared by `blood-obs/scripts/build.sh`)
- `OBS_APP=/Applications/OBS.app`

Override with absolute paths as needed. Quit OBS before changing installed
plugins. Move `BloodDemo.plugin` outside the plugins directory first: loading
two static Blood UI hosts can cause Objective-C class-name collisions.

```sh
./scripts/build-obs-plugin.sh           # build, sign, test
./scripts/build-obs-plugin.sh install   # same checks, then install
./scripts/build-obs-plugin.sh uninstall # remove only BloodChat.plugin
```

The bundle is `.build/obs/BloodChat.plugin`. Install copies it to
`~/Library/Application Support/obs-studio/plugins/BloodChat.plugin`. Uninstall
leaves dock preferences intact. Signing is ad hoc for local development.
Only Inter fonts and their license are copied to Resources. `otool -L` should
show `@rpath/` for libobs, obs-frontend-api and Qt; the runtime path is
`@executable_path/../Frameworks`. No Qt runtime is bundled. `nm -gU` should
show only five OBS module entry points.

## Implementation

- `obs/workspace.blood`, `obs/app/package.blood`, `obs/scripts/stage.py`:
  a dedicated workspace assembled in `.build/obs-work`. Blood requires members
  inside the checkout. The script takes whole source files and named sections
  from `src/` in the same `blood_chat` namespace. It omits worker startup,
  account persistence, native chrome and desktop effects. It adjusts the
  staged tab strip's traffic-light inset and disconnected/sign-in text. When
  changing declaration boundaries or the title strip, check staging and the
  native harness. Edit shared logic in `src/`, never the generated copies.
  Dock-only drawing lives in `obs/app/dock.blood`: one pane, no topbar tabs,
  search, split or settings chrome, and a channel picker opened from the pane
  header name.
- `obs/vendor/obs_dock/` and `obs/scripts/archive.{sh,py}` come from
  `brendonovich/blood-obs`. Local changes release the widget on hide, use a
  chat-sized default and stage the pinned `image` package. The archive script
  strips framework flags only in a temporary SDK copy. `obs/CMakeLists.txt`
  links `libdock.a` into an OBS module with the system frameworks and the
  libraries from OBS. `dock.h` is the generated ABI.
- `obs/app/dock.blood`: `dock_create`, `dock_resources`, `dock_event`,
  `dock_frame` and `dock_destroy` run on Qt's GUI thread, with
  `dock_user_open`, `dock_user_event`, `dock_user_frame` and
  `dock_user_close` driving the optional user-profile surface. The same
  headless runner opens `AppWin.User` alongside `AppWin.Main` while a user
  window is open, sharing the one IPC connection, images and session state.
  The headless Metal runner uses zero idle wait. Qt forwards logical mouse,
  wheel, key, scalar text and focus events; the timer supplies the latest
  logical size. Resize posts a host event, and a backing-scale change recreates
  the runner, reapplies bundled fonts and requests visible images again. Dirty
  turns advance Blood's input router and paint its updated scene. The host
  reads premultiplied BGRA8 sRGB into the Qt back image; QPainter paints the
  front image. Idle turns skip readback. Hiding or closing ends the connection,
  joins the worker and releases the runner. Showing starts a new session.
- `obs/vendor/obs_dock/plugin.cpp`: the main pane is registered with
  `obs_frontend_add_dock_by_id`. The user profile uses a lazily created
  `QDockWidget`/custom `QWidget` surface registered with
  `obs_frontend_add_custom_qdock`; clicking a chatter's name shows it floating
  near the main OBS window, and closing it (title-bar close, inner close button,
  or `Esc`) closes the Blood window. It hides when the main dock hides or
  releases its state. Hiding the main dock keeps the connection lifecycle
  unchanged.
- `obs/app/link.blood`: one joinable Blood OS thread handles Unix IPC,
  JSON, file reads/writes and image decoding. It uses the same UID check,
  framing, bounded mailboxes, heartbeat and generation-checked asset cache
  as the desktop. The dock uploads its own textures. See [chat-core.md](chat-core.md)
  for protocol v2 and daemon ownership. Reconnect clears stale projection
  data and outstanding commands, replays the global snapshot, then watches
  open panes. A queued send carries the active login and command ID; a lost
  acknowledgement never causes an automatic retry.

## Layout and behavior

The dock reads `~/.config/blood-chat/settings.json` on creation and atomically
saves its single target pane in `~/.config/blood-chat/dock.json`. It never
writes desktop layout or settings. It has no tabs, splits, search or settings
chrome: just one pane and its composer. Clicking the channel name in the pane
header opens the picker to retarget the pane or join another channel. Older
multi-tab dock layouts collapse to the active pane's channel. The picker lists
the daemon's membership; explicitly joining a new channel changes shared
membership. The first joined channel opens when there is no valid saved target.
A global leave clears the pane if it was showing that channel, then falls back
to the first joined channel. Drafts, unread, scroll, pause and textures are
local and are discarded on hide/close. Clicking a chatter's name or an
@mention opens the shared Profile window (same `AppState.user_window` and
`draw_user_window` as the desktop) in a floating OBS dock window: a top bar
with close button, an info/statistics/actions pane, and a chat-history pane
with the latest 200 session messages. Twitch profile fields and optional
statistics come from Helix while signed in; unavailable stats are not shown.
Actions are local block/unblock plus timeout/ban when the active account can
moderate the channel. The profile is session-local and closes on disconnect.
The dock does not deliver desktop notifications.

## Verification and limitations

The build runs `obs/app/dock_tests.blood` and the vendored input tests.
`obs/scripts/check.py` uses temporary homes, a fixture Unix socket and
`obs/check.cpp` linked against the generated archive. It checks selective
watches, snapshot reception, a synthetic composer send with the public
sender, EOF, separate layout persistence, offline rendering, idle frames,
1×/2× resizing and repeated teardown/recreation. No Twitch send is needed.

For a widget-only screenshot, quit OBS, then run:

```sh
open -a OBS --env BLOOD_CHAT_DOCK_GRAB="$PWD/.build/obs/dock.png"
```

`obs/probe.hpp` shows the dock and captures its widget only when this variable
is set. The image can contain real chat and the sender's display name. Look
for `dev.brendonovich.blood-chat` in `~/Library/Application Support/obs-studio/logs/`.
Quit OBS normally and check for `Blood state released`.

Limitations: no IME composition or fractional scale; OBS can intercept shortcuts.
Input is bounded and mouse moves are coalesced. GPU readback is synchronous;
long frames can delay the OBS interface. Closing waits for the worker to finish
its current operation. Large snapshots inherit the daemon's frame limits.
Multiple Blood plugins, sustained high-volume streams and hot unload are untested.
