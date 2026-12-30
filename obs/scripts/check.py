"""Exercise the real dock exports against a private, deterministic v1 server."""
import json
import os
from pathlib import Path
import socket
import subprocess
import sys
import tempfile
import threading

out = Path(sys.argv[1]).resolve()


def serve(listener, received):
    for _ in range(2):
        with listener.accept()[0] as peer, peer.makefile("rb") as stream:
            def emit(**event):
                peer.sendall(json.dumps(event).encode() + b"\n")

            peer.settimeout(10)
            assert json.loads(stream.readline()) == {"Hello": {"version": 4}}
            emit(Welcome=dict(version=4))
            emit(SnapshotBegin=dict(channel=""))
            emit(Status=dict(text="Online", online=True))
            emit(ChannelsChanged=dict(joined=["studio", "unopened"]))
            emit(AccountsChanged=dict(accounts=[dict(login="host")], active="host", client_id="public",
                                       reset_badges=False, reset_emotes=False, validated=False))
            emit(SnapshotEnd=dict(channel=""))
            for line in stream:
                cmd = json.loads(line)
                received.append(cmd)
                if "Watch" in cmd:
                    assert cmd["Watch"]["channel"] == "studio"
                    msg = dict(seq=1, id="1", channel="studio", author="guest", display="Guest", color=0,
                               badges=[], text="Welcome to the studio!", emotes="", time="12:34",
                               kind=0, highlight=False, mention=False, first_msg=False, bits=0)
                    emit(SnapshotBegin=dict(channel="studio"))
                    emit(ChannelState=dict(channel="studio", room_id="123", live=True, display="Studio", history=[msg], has_older=False))
                    emit(SnapshotEnd=dict(channel="studio"))
                elif "History" in cmd:
                    emit(HistoryPage=dict(channel=cmd["History"]["channel"], messages=[], has_older=False))
                elif "Send" in cmd:
                    emit(SendQueued=dict(command_id=cmd["Send"]["command_id"]))
                elif cmd == "Ping":
                    peer.sendall(b'"Pong"\n')


with tempfile.TemporaryDirectory(prefix="bc-", dir="/tmp") as home, socket.socket(socket.AF_UNIX) as listener:
    folder = Path(home) / ".local/share/blood-chat/run"
    folder.mkdir(mode=0o700, parents=True)
    config = Path(home) / ".config/blood-chat"
    config.mkdir(parents=True)
    desktop = config / "layout.json"
    desktop.write_text("desktop sentinel")
    listener.bind(str(folder / "chat"))
    os.chmod(folder / "chat", 0o600)
    listener.listen()
    listener.settimeout(10)
    received = []
    thread = threading.Thread(target=serve, args=(listener, received), daemon=True)
    thread.start()
    subprocess.run([out / "check_chat", out / "BloodChat.plugin/Contents/Resources"],
                   env=dict(os.environ, HOME=home), check=True, timeout=30)
    thread.join(2)
    assert not thread.is_alive(), received
    assert received.count({"Watch": {"channel": "studio"}}) == 2, received
    assert [c["Send"] for c in received if "Send" in c] == [
        dict(channel="studio", expected_login="host", text="hi", command_id=1)
    ], received
    assert desktop.read_text() == "desktop sentinel"
    assert json.loads((config / "dock.json").read_text())["tabs"][0]["panes"][0]["channel"] == "studio"
    print("dock: private layout, two connections, snapshot, selective watch, composer send and EOF OK")

with tempfile.TemporaryDirectory(prefix="bc-off-", dir="/tmp") as home:
    subprocess.run([out / "check_chat", out / "BloodChat.plugin/Contents/Resources", "--offline"],
                   env=dict(os.environ, HOME=home), check=True, timeout=15)
    assert not (Path(home) / ".config/blood-chat/dock.json").exists()
    print("dock: daemon unavailable, offline render and reshow OK")
