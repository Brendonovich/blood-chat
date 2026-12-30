# Distributions

## macOS (arm64)

Requires macOS 15+ on Apple Silicon, Xcode Command Line Tools, CMake 3.22+,
Python 3, Git, OBS 32.0.4 in `/Applications/OBS.app`, the OBS Qt 6.8.3 SDK
(`QT_SDK`, default `../blood-obs/.build/qt`) and the pinned Blood toolchain.

```sh
export CODE_SIGN_IDENTITY="Developer ID Application: Spacedrive Technology Inc. (XF923AZS22)"
./scripts/package-macos.sh
```

Artifacts land in `.build/dist/`:

- `Blood-Chat-<version>-macos-arm64.dmg` — app disk image with an `/Applications` shortcut.
- `Blood-Chat-<version>-macos-arm64.zip` — app bundle zip.
- `BloodChat-OBS-<version>-macos-arm64.zip` — `BloodChat.plugin`, for
  `~/Library/Application Support/obs-studio/plugins/`.
- `SHA256SUMS.txt`.

The app is signed with hardened runtime when `CODE_SIGN_IDENTITY` is a real
identity; the OBS plugin is signed with the same identity without hardened
runtime. Both scripts fall back to ad-hoc signing (`-`) when the variable is
unset. Notarization is not wired up yet: store credentials with
`xcrun notarytool store-credentials`, then submit and staple the DMG/ZIP.

## Windows (planned)

There is no Windows artifact yet. The current app and OBS plugin are macOS-only;
the following pieces are needed before a Windows distribution can be built and
trusted:

1. **Platform layer in `package.blood`** — add a `windows: Link` FFI block. It
   needs Win32 implementations for every `bc_*` symbol:
   - `libs/irc_tls/tls_win.c`: blocking TLS 1.2 via Schannel implementing
     `bc_tls_open/read/write/close` (`tls_stub.c` currently fails every call,
     so Windows cannot join Twitch IRC).
   - `libs/ipc/win.c`: replace POSIX Unix sockets and `libs/ipc/local.c` with
     named pipes or authenticated loopback TCP. Branch `src/ipc.blood` and the
     daemon/client paths away from `std.sys.Unix` on Windows; `bc_ipc_uid`,
     `bc_ipc_directory`, `bc_ipc_reap` and `bc_ipc_buffer` all assume POSIX.
   - `libs/mac_chrome/mac_chrome_win.c`: Win32 window chrome, focus, hover and
     frame geometry, or gate the macOS-only title-strip/tooltip adjustments.
2. **Paths and shell integration** — `src/worker.blood` builds
   `$HOME/.config/blood-chat` and `$HOME/.local/share/blood-chat`; use
   `%APPDATA%` / `%LOCALAPPDATA%` equivalents. Review `src/main.blood` and
   `ui.desktop` usage for anything relying on macOS-only behaviour.
3. **Toolchain and packaging** — Blood's `windows-x64` target
   (`x86_64-pc-windows-msvc`) is experimental and needs Clang 16+,
   `lld-link.exe`, Visual Studio Build Tools and the Windows 10/11 SDK. Build
   on a native Windows runner, then ship a PE executable (optionally with an
   installer). This Mac has no `lld-link` or Windows SDK, so cross-building
   cannot be verified here.
4. **OBS plugin** — `obs/vendor/obs_dock/plugin.cpp` and
   `obs/vendor/obs_dock/plugin.cmake` target the macOS OBS 32.0.4 / Qt 6.8.3 /
   Metal setup and link Blood's macOS `staticlib`. A Windows plugin needs a
   D3D12/Blood Windows dock build, Windows OBS headers/import libs and the
   matching Qt 6.8.3 MSVC SDK; Blood's `staticlib` output is currently not
   supported for Windows targets.

Suggested CI follow-up (once the port lands): a `macos-15` job running
`scripts/package-macos.sh` (installing OBS 32.0.4 and the OBS Qt SDK first) and
a `windows-2025` job building the Blood app and OBS plugin, with signing and
notarization credentials stored as repository secrets and all artifacts
attached to a GitHub release.
