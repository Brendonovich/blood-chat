# Distributions

GitHub Actions (`.github/workflows/release.yml`) builds macOS and Windows artifacts
on every `v*` tag and attaches them to a GitHub Release. Use
**Actions → Release → Run workflow** to build artifacts without cutting a release.
Signing/notarization is intentionally skipped in CI (macOS bundles are ad-hoc signed).

## macOS (arm64)

Artifacts:

- `Blood-Chat-<version>-macos-arm64.dmg` — app disk image with an `/Applications` shortcut.
- `Blood-Chat-<version>-macos-arm64.zip` — app bundle zip.
- `BloodChat-OBS-<version>-macos-arm64.zip` — `BloodChat.plugin`, for
  `~/Library/Application Support/obs-studio/plugins/`.
- `SHA256SUMS.txt`.

The workflow bootstraps the pinned Blood toolchain, installs OBS Studio 32.0.4 and
the matching OBS Qt 6.8.3 SDK, and runs `scripts/package-macos.sh`. The same script
can be run locally:

```sh
export CODE_SIGN_IDENTITY="Developer ID Application: Spacedrive Technology Inc. (XF923AZS22)"
./scripts/package-macos.sh
```

The app is signed with hardened runtime when `CODE_SIGN_IDENTITY` is a real
identity; the OBS plugin is signed with the same identity without hardened
runtime. Both scripts fall back to ad-hoc signing (`-`) when the variable is
unset. For notarization, store credentials with
`xcrun notarytool store-credentials`, sign with a Developer ID, notarize and
staple the app/DMG, then rebuild the zip from the stapled app.

## Windows (x64)

Artifact: `Blood-Chat-<version>-windows-x64.zip`, containing `Blood Chat/blood-chat.exe`
and the bundled `fonts/` directory.

The Windows job bootstraps the same pinned Blood compiler from the v0.0.26
Windows seed, runs `blood check`, builds with `--release`, and smoke-tests that
`--daemon` publishes its loopback IPC address and exits on `--stop`.

Platform details:

- **IPC** — Windows uses loopback TCP (`127.0.0.1:<ephemeral>`) with the port
  published under `%USERPROFILE%\.local\share\blood-chat\run\chat.addr`; macOS
  continues to use Unix-domain sockets.
- **TLS** — Twitch IRC uses a Schannel TLS 1.2 shim (`libs/irc_tls/tls_win.c`)
  with certificate chain and hostname validation. Blood's pure TLS 1.3 stack
  still handles HTTPS/auth/metadata.
- **OBS plugin** — Windows OBS plugin is not built yet: `obs/vendor/obs_dock`
  targets macOS OBS 32.0.4/Qt 6.8.3/Metal and Blood's macOS `staticlib`. The
  release includes the macOS OBS `BloodChat.plugin` only.
- **Signing** — Windows binaries are unsigned (SmartScreen may warn).

## Local development

Requirements on macOS: macOS 15+ on Apple Silicon, Xcode Command Line Tools,
CMake 3.22+, Python 3, Git, OBS 32.0.4 and its Qt SDK as above. Build the toolchain
with `./scripts/bootstrap.sh`; on Windows use `./scripts/bootstrap-windows.ps1`.
