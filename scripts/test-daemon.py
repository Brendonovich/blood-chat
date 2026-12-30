#!/usr/bin/env python3
"""Integration check with an isolated HOME and the built daemon."""
import json
import os
from pathlib import Path
import socket
import stat
import subprocess
import tempfile
import time

binary = Path(__file__).resolve().parents[1] / ".build/blood-chat"


def connect():
    deadline = time.monotonic() + 6
    while True:
        with_socket = socket.socket(socket.AF_UNIX)
        with_socket.settimeout(5)
        try:
            with_socket.connect(str(path))
            return with_socket
        except (FileNotFoundError, ConnectionRefusedError):
            with_socket.close()
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.03)


def send(sock, command):
    sock.sendall(json.dumps(command).encode() + b"\n")


def through(stream, end):
    events = []
    for _ in range(4096):
        event = json.loads(stream.readline())
        events.append(event)
        if end in event:
            return events
    raise AssertionError(end)


def check_rejections():
    for record in [b'\xff', b'{"SubmitToken":{"token":"never-echo"', b'{"Hello":{"version":999}}']:
        with connect() as sock, sock.makefile("rb") as stream:
            sock.sendall(record + b"\n")
            line = stream.readline()
            assert b"never-echo" not in line and "Error" in json.loads(line)
            assert stream.read(1) == b""


def check(first):
    with connect() as sock, sock.makefile("rb") as stream:
        send(sock, {"Hello": {"version": 2}})
        events = through(stream, "SnapshotEnd")
        assert events[0] == {"Welcome": {"version": 2}}, events[0]
        membership = next(e["ChannelsChanged"]["joined"] for e in events if "ChannelsChanged" in e)
        assert membership == (["one", "two"] if first else ["two"]), membership
        if first:
            send(sock, {"Leave": {"channel": "one"}})
            through(stream, "ChannelsChanged")
            send(sock, {"SetRules": {"highlights": ["hello"], "ignores": []}})
            through(stream, "Rules")
        else:
            assert {"Rules": {"highlights": ["hello"], "ignores": []}} in events
        send(sock, {"Watch": {"channel": "two"}})
        snapshot = through(stream, "SnapshotEnd")
        assert next(e["ChannelState"]["channel"] for e in snapshot if "ChannelState" in e) == "two"
        send(sock, "Ping")
        through(stream, "Pong")


with tempfile.TemporaryDirectory(prefix="bc-", dir="/tmp") as home:
    env = dict(os.environ, HOME=home)
    path = Path(home) / ".local/share/blood-chat/run/chat"
    config = Path(home) / ".config/blood-chat"
    config.mkdir(parents=True)
    (config / "layout.json").write_text(json.dumps({
        "channels": ["one"], "tabs": [{"panes": [{"channel": "two"}], "active": 0}], "active_tab": 0
    }))
    for first in [True, False]:
        proc = subprocess.Popen([binary, "--daemon"], env=env)
        try:
            check(first)
            check_rejections()
            assert stat.S_IMODE(path.stat().st_mode) == 0o600
            assert stat.S_IMODE(path.parent.stat().st_mode) == 0o700
            assert stat.S_IMODE((config / "daemon.json").stat().st_mode) == 0o600
            subprocess.run([binary, "--daemon"], env=env, timeout=5, check=True)
            check(False)
            assert proc.poll() is None
            print("snapshot, reconnect, lock, permissions OK", proc.pid)
            subprocess.run([binary, "--stop"], env=env, timeout=8, check=True)
            assert proc.wait(timeout=60) == 0 and not path.exists()
        finally:
            if proc.poll() is None:
                proc.kill()
                proc.wait()
    print("restart, migration, rules and clean shutdown OK")
