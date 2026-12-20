"""End-to-end: the compiled marstek_meter host binary against a fake CT.

Runs the real firmware code path — the UDP socket, the reader, the sensors
and ct002 relaying them to a battery — against a UDP server that behaves like
a CT: it answers only requests naming its own type, to the address and port
they came from. What it checks is what the user sees in the log, and what a
battery polling the device is told.

Skipped when the ESPHome CLI is not installed. Runs in CI in the
`ct002-host-e2e` job, which selects everything marked `esphome_e2e`.
"""

from __future__ import annotations

import os
import queue
import re
import shutil
import signal
import socket
import subprocess
import threading
import time
from collections.abc import Iterator
from pathlib import Path

import pytest

from astrameter.ct002.protocol import build_payload, parse_request

HERE = Path(__file__).parent
REPO_ROOT = HERE.parent.parent.parent
HOST_YAML = HERE / "test.host.yaml"
HOST_BINARY = (
    HERE
    / ".esphome"
    / "build"
    / "marstek-meter-host-test"
    / ".pioenvs"
    / "marstek-meter-host-test"
    / "program"
)

# All fixed in test.host.yaml.
CT_PORT = 18345
CT002_PORT = 12346
CT_MAC = "aabbccddeeff"

pytestmark = [
    pytest.mark.esphome_e2e,
    pytest.mark.skipif(
        shutil.which("esphome") is None,
        reason="esphome CLI not on PATH; install with `uv tool install esphome`",
    ),
]


class FakeCt:
    """A CT that answers only requests naming its type, as the firmware does."""

    def __init__(self) -> None:
        self.ct_type = "HME-3"
        self.ct_mac = CT_MAC
        self.phases = (400, -150, 25)
        self.answering = True
        self.requests: list[list[str]] = []
        self._lock = threading.Lock()
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("127.0.0.1", CT_PORT))
        self.sock.settimeout(0.2)
        self._stop = threading.Event()
        self.thread = threading.Thread(target=self._serve, daemon=True)

    def set(self, **kw) -> None:
        with self._lock:
            for k, v in kw.items():
                setattr(self, k, v)

    def _serve(self) -> None:
        while not self._stop.is_set():
            try:
                data, addr = self.sock.recvfrom(1024)
            except TimeoutError:
                continue
            fields, _ = parse_request(data)
            if fields is None:
                continue
            with self._lock:
                self.requests.append(fields)
                if not self.answering or fields[2] != self.ct_type:
                    continue
                phases, ct_type, ct_mac = self.phases, self.ct_type, self.ct_mac
            reply = [ct_type, ct_mac, fields[0], fields[1]]
            reply += [str(p) for p in phases] + [str(sum(phases))]
            reply += ["0", "0", "0", "0", "-50", "7"] + ["0"] * 10
            self.sock.sendto(bytes(build_payload(reply)), addr)

    def close(self) -> None:
        self._stop.set()
        self.thread.join(timeout=2)
        self.sock.close()


class LogReader:
    """The binary's stdout, line by line, ANSI colours stripped."""

    _ANSI = re.compile(r"\x1b\[[0-9;]*m")

    def __init__(self, proc: subprocess.Popen) -> None:
        self.lines: queue.Queue[str] = queue.Queue()
        self.seen: list[str] = []
        assert proc.stdout is not None
        stream = proc.stdout

        def pump() -> None:
            for raw in iter(stream.readline, b""):
                self.lines.put(self._ANSI.sub("", raw.decode(errors="replace")))

        threading.Thread(target=pump, daemon=True).start()

    def wait_for(self, pattern: str, timeout: float = 15.0) -> re.Match[str]:
        rx = re.compile(pattern)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                line = self.lines.get(timeout=0.2)
            except queue.Empty:
                continue
            self.seen.append(line)
            if m := rx.search(line):
                return m
        tail = "".join(self.seen[-40:])
        raise AssertionError(
            f"no log line matching {pattern!r} within {timeout}s:\n{tail}"
        )


def _state(sensor: str, watts: int) -> str:
    # sensor.cpp logs every publish as  'Name' >> 400 W
    return rf"'{sensor}' >> {watts}(\.0+)? W"


def _port_free(port: int) -> bool:
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            s.bind(("127.0.0.1", port))
        except OSError:
            return False
    return True


@pytest.fixture(scope="module")
def host_binary() -> Path:
    if not HOST_BINARY.exists():
        subprocess.run(
            ["esphome", "compile", str(HOST_YAML)], check=True, cwd=REPO_ROOT
        )
    assert HOST_BINARY.exists(), f"expected host binary at {HOST_BINARY}"
    return HOST_BINARY


@pytest.fixture
def ct() -> Iterator[FakeCt]:
    if not _port_free(CT_PORT):
        pytest.skip(f"UDP port {CT_PORT} is in use")
    fake = FakeCt()
    fake.thread.start()
    yield fake
    fake.close()


@pytest.fixture
def firmware(host_binary: Path, ct: FakeCt) -> Iterator[LogReader]:
    if not _port_free(CT002_PORT):
        pytest.skip(f"UDP port {CT002_PORT} is in use")
    proc = subprocess.Popen(
        [str(host_binary)],
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
        preexec_fn=os.setsid,
    )
    try:
        yield LogReader(proc)
    finally:
        os.killpg(os.getpgid(proc.pid), signal.SIGTERM)
        try:
            proc.wait(timeout=2.0)
        except subprocess.TimeoutExpired:
            os.killpg(os.getpgid(proc.pid), signal.SIGKILL)
            proc.wait()


def _battery_poll() -> list[str]:
    """One battery's CT002 request to the firmware's emulator; its reply."""
    request = build_payload(
        ["HMG-50", "AABBCCDDEEFF", "HME-4", "000000000000", "A", "0"]
    )
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.settimeout(2.0)
        s.sendto(request, ("127.0.0.1", CT002_PORT))
        reply, _ = s.recvfrom(1024)
    fields, err = parse_request(reply)
    assert err is None and fields is not None, err
    return fields


@pytest.mark.timeout(120, func_only=True)
def test_finds_the_ct_and_relays_its_reading(ct: FakeCt, firmware: LogReader) -> None:
    # The CT answers HME-3 only, so the reader has to work its way there.
    firmware.wait_for(r"Found HME-3 CT aabbccddeeff at 127\.0\.0\.1")
    firmware.wait_for(_state("Grid L1", 400))
    firmware.wait_for(_state("Grid L2", -150))
    firmware.wait_for(_state("Grid L3", 25))
    firmware.wait_for(_state("Grid Total", 275))

    # Polled as an idle battery that takes no part, naming the CT once known:
    # the next poll after the reply that identified it.
    deadline = time.monotonic() + 5.0
    while True:
        with ct._lock:
            last = ct.requests[-1]
        if last[3] == CT_MAC or time.monotonic() > deadline:
            break
        time.sleep(0.1)
    assert last[0] == "VNSE3-0"
    assert last[1].startswith("02a57e")
    assert last[2:] == ["HME-3", CT_MAC, "0", "0", "0"]

    # A battery polling this device is told what the CT measured.
    fields = _battery_poll()
    assert [int(v) for v in fields[4:7]] == [400, -150, 25]

    ct.set(phases=(-800, 0, 100))
    firmware.wait_for(_state("Grid L1", -800))
    firmware.wait_for(_state("Grid Total", -700))


@pytest.mark.timeout(120, func_only=True)
def test_refuses_an_astrameter_emulator(ct: FakeCt, firmware: LogReader) -> None:
    # A CT that AstraMeter registered in the Marstek cloud is an emulator.
    ct.set(ct_mac="02b250123456")
    firmware.wait_for(r"answered as an AstraMeter emulator, not a real CT")
    ct.set(ct_mac=CT_MAC)
    firmware.wait_for(_state("Grid L1", 400))


@pytest.mark.timeout(120, func_only=True)
def test_a_silent_ct_is_no_reading(ct: FakeCt, firmware: LogReader) -> None:
    firmware.wait_for(_state("Grid L1", 400))
    ct.set(answering=False)
    firmware.wait_for(r"No reply from the CT at 127\.0\.0\.1 for over 3 s")
    firmware.wait_for(r"'Grid L1' >> nan W")
    ct.set(answering=True)
    firmware.wait_for(_state("Grid L1", 400))
