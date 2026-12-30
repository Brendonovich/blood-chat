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

Artifacts:

- `Blood-Chat-<version>-windows-x64-setup.exe` — Inno Setup installer. Installs
  per-user by default (no UAC; all-users install is available from the wizard),
  adds Start Menu and optional desktop shortcuts, registers the `bloodchat://`
  OAuth deep-link scheme, and includes an uninstaller in Settings → Apps.
  User settings and chat logs stay in `%USERPROFILE%` and are kept on uninstall.
- `Blood-Chat-<version>-windows-x64.zip` — portable copy of `Blood Chat/` with
  `blood-chat.exe`, fonts, license and README.
- `BloodChat-OBS-<version>-windows-x64.zip` — Windows OBS plugin package.

The Windows job bootstraps the same pinned Blood compiler from the v0.0.26
Windows seed, runs `blood check`, and runs `scripts/package-windows.ps1`, which
builds with `--release`, produces both app artifacts and compiles the installer
with Inno Setup 6 (`ISCC.exe`, installed via Chocolatey on the runner if absent).
The job then smoke-tests that `--daemon` publishes its loopback IPC address and
exits on `--stop`.

Build locally on Windows with:

```powershell
./scripts/package-windows.ps1 -Blood "C:\blood-toolchain\blood.exe"
```

Pass `-Iscc <path-to-ISCC.exe>` if Inno Setup is in a non-standard location, or
`-SkipInstaller` to produce only the portable zip. The installer script lives at
`resources/windows/blood-chat.iss`.

Platform details:

- **IPC** — Windows uses loopback TCP (`127.0.0.1:<ephemeral>`) with the port
  published under `%USERPROFILE%\.local\share\blood-chat\run\chat.addr`; macOS
  continues to use Unix-domain sockets.
- **TLS** — Twitch IRC uses a Schannel TLS 1.2 shim (`libs/irc_tls/tls_win.c`)
  with certificate chain and hostname validation. Blood's pure TLS 1.3 stack
  still handles HTTPS/auth/metadata.
- **Signing** — Windows binaries and the installer are unsigned (SmartScreen may warn).

## Local development

Requirements on macOS: macOS 15+ on Apple Silicon, Xcode Command Line Tools,
CMake 3.22+, Python 3, Git, OBS 32.0.4 and its Qt SDK as above. Build the toolchain
with `./scripts/bootstrap.sh`; on Windows use `./scripts/bootstrap-windows.ps1`.
