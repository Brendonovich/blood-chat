#!/usr/bin/env python3
"""Assemble the client-only package. Never edit or copy the desktop checkout in place."""
from pathlib import Path
import shutil

root = Path(__file__).resolve().parents[2]
out = root / ".build/obs-work"
app = out / "app"
if out.exists():
    shutil.rmtree(out)
for name in ["app", "vendor/obs_dock"]:
    shutil.copytree(root / "obs" / name, out / name)
shutil.copyfile(root / "obs/workspace.blood", out / "workspace.blood")
shutil.copyfile(root / "libs/ipc/local.c", app / "local.c")
shutil.copyfile(root / "libs/ipc/win.c", app / "win.c")


def source(name):
    return (root / "src" / (name + ".blood")).read_text(encoding="utf-8")


def parts(name, *ranges):
    """Named declaration boundaries fail the build if a shared section moves."""
    text = source(name)
    result = []
    for start, end in ranges:
        i = text.index(start)
        j = text.index(end, i) if end else len(text)
        result.append(text[i:j].strip())
    return "\n\n".join(result)


def put(name, text):
    if not text.startswith("namespace "):
        text = "namespace blood_chat\n\n" + text
    (app / ("shared_" + name + ".blood")).write_text(text.rstrip() + "\n", encoding="utf-8")


for name in ["state", "msg", "emojis", "protocol", "projection", "ipc"]:
    put(name, source(name))
put("model", parts("model", ("namespace", "@derive(std.Json, Eq, Show)\npub struct AccountEntry"),
                   ("/// Registered public", None)).replace("pub fn AccountFile.empty() -> AccountFile { AccountFile {} }", ""))
put("metadata", parts("core_state", ("namespace", "pub struct CoreChannel"),
                      ("fn retain_message", "fn ingest"), ("fn joined_contains", "fn init_core"))
    + "\n" + parts("core_update", ("fn merge_emotes", "fn account_snapshot")))
assets_text = source("assets")
if "fn store_asset_bytes" in assets_text:
    put("util", parts("worker", ("pub const PROV_BTTV", "fn push_event"), ("fn is_quit", "fn drain_ui_cmds"),
                      ("fn env_home", "fn append_log"), ("fn delay_clamped", "pub fn image_worker")))
    assets_src = parts("assets", ("const ASSET_SLOTS", "fn store_asset_bytes"), ("fn read_asset", None))
    assets_src = assets_src + "\n\n" + parts("persistence", ("fn write_private_bytes", "fn restore_daemon"))
    put("assets", assets_src)
    common = parts("main", ("fn logs_dir", "fn load_settings"),
                   ("fn write_text_atomic", "fn save_settings_and_layout"), ("fn toast", "fn fonts_dir"),
                   ("fn refresh_settings_inputs", "fn run_effects"), ("fn sync_chat_panes", "fn sync_tooltip_window"))
else:
    put("util", parts("worker", ("pub const PROV_BTTV", "fn push_event"), ("fn is_quit", "fn drain_ui_cmds"),
                      ("fn env_home", "/// Local"), ("fn delay_clamped", "pub fn image_worker")))
    put("assets", parts("assets", ("const ASSET_SLOTS", "struct Download"), ("fn asset_path", "fn publish_assets"),
                        ("fn read_asset", None)))
    common = parts("main", ("fn write_text_atomic", "fn save_settings_and_layout"), ("fn toast", "fn fonts_dir"),
                   ("fn refresh_settings_inputs", "fn run_effects"), ("fn sync_chat_panes", "fn sync_tooltip_window"))
put("link", parts("desktop_link", ("fn reset_projection", "fn receive_desktop"), ("fn command_cost", "fn desktop_update")))
put("client", parts("client", ("namespace", "fn spawn_daemon"), ("fn start_wire", "fn stop_daemon"),
                    ("fn receive_event", "fn client_session")))
# The headless viewport is authoritative. Never query the desktop AppKit window.
common = common.replace("ui.WindowHost, MacChrome", "ui.WindowHost")
common = common[:common.index("            // The host window")] + common[common.index("            let ti = active_tab_index(s)", common.index("fn sync_chat_panes")):]
put("update", common)
# Same Blood view tree, without macOS traffic-light clearance.
ui = source("ui")
i, j = ui.index("fn topbar_needs_compact"), ui.index("fn menu_action")
ui = ui[:i] + ui[i:j].replace("82.0", "8.0") + ui[j:]
ui = ui.replace('"Connecting to Twitch chat…"', 's.status_text.clone()')
ui = ui.replace('let p: str = "Message "\n                    p.push(display_name_for(s, ch.clone()))\n                    p', '"Sign in via Blood Chat".clone()')
put("ui", ui)
