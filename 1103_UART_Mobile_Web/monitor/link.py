from __future__ import annotations

from dataclasses import dataclass
from datetime import datetime
import math
import queue
import threading
import time
from typing import Any

from .cache import TelemetryCache


@dataclass(frozen=True)
class SyncCommand:
    request_id: int
    packet: bytes
    requested: datetime


class SerialLink:
    """Owns the serial or simulation transport and a single sync worker."""

    def __init__(
        self,
        cache: TelemetryCache,
        *,
        port: str | None = None,
        baudrate: int = 115200,
        simulate: bool = False,
    ) -> None:
        self.cache = cache
        self.port = port
        self.baudrate = baudrate
        self.simulate = simulate
        self._serial: Any = None
        self._stop = threading.Event()
        self._connected = threading.Event()
        self._write_lock = threading.Lock()
        self._sync_queue: queue.Queue[SyncCommand] = queue.Queue(maxsize=2)
        self._threads: list[threading.Thread] = []
        self._sample_sequence = 0
        self._last_transport_error = ""

    def start(self) -> None:
        transport = (
            self._simulation_loop if self.simulate else self._serial_loop
        )
        worker = self._sync_loop
        self._threads = [
            threading.Thread(target=transport, name="transport", daemon=True),
            threading.Thread(target=worker, name="sync-worker", daemon=True),
        ]
        for thread in self._threads:
            thread.start()

    def stop(self) -> None:
        self._stop.set()
        with self._write_lock:
            if self._serial is not None:
                try:
                    self._serial.close()
                except Exception:
                    pass
        for thread in self._threads:
            thread.join(timeout=2.0)

    def is_connected(self) -> bool:
        return self._connected.is_set()

    def enqueue_sync(self, command: SyncCommand) -> bool:
        if not self.is_connected():
            return False
        try:
            self._sync_queue.put_nowait(command)
            return True
        except queue.Full:
            return False

    def status(self) -> tuple[bool, str, dict[str, Any]]:
        detail: dict[str, Any] = {"baudrate": self.baudrate}
        if self.simulate:
            mode = "SIMULATION"
            detail["port"] = "SIMULATED"
        else:
            mode = "SERIAL"
            detail["port"] = self.port or ""
        if self._last_transport_error:
            detail["error"] = self._last_transport_error
        return self.is_connected(), mode, detail

    def _serial_loop(self) -> None:
        try:
            import serial
        except ImportError:
            self._last_transport_error = "pyserial is not installed"
            return

        if not self.port:
            self._last_transport_error = "serial port was not supplied"
            return

        while not self._stop.is_set():
            try:
                connection = serial.Serial(
                    self.port,
                    self.baudrate,
                    timeout=0.25,
                    write_timeout=1.0,
                )
                with self._write_lock:
                    self._serial = connection
                self._connected.set()
                self._last_transport_error = ""
                self._read_serial(connection)
            except Exception as exc:
                self._last_transport_error = f"{type(exc).__name__}: {exc}"
            finally:
                self._connected.clear()
                with self._write_lock:
                    connection = self._serial
                    self._serial = None
                if connection is not None:
                    try:
                        connection.close()
                    except Exception:
                        pass
            self._stop.wait(2.0)

    def _read_serial(self, connection: Any) -> None:
        while not self._stop.is_set():
            raw = connection.readline()
            if not raw:
                continue
            text = raw.decode("ascii", errors="replace")
            try:
                self.cache.ingest_line(text)
            except ValueError:
                continue

    def _write(self, payload: bytes) -> None:
        with self._write_lock:
            connection = self._serial
            if connection is None:
                raise RuntimeError("serial connection is not open")
            connection.write(payload)
            connection.flush()

    def _sync_loop(self) -> None:
        while not self._stop.is_set():
            try:
                command = self._sync_queue.get(timeout=0.25)
            except queue.Empty:
                continue
            try:
                self._run_sync(command)
            except Exception as exc:
                self.cache.fail_sync(
                    command.request_id,
                    f"校时通信失败：{type(exc).__name__}",
                )
            finally:
                self._sync_queue.task_done()

    def _run_sync(self, command: SyncCommand) -> None:
        self.cache.mark_sync_waiting_ack(command.request_id)

        if self.simulate:
            self._simulate_sync(command)
            return

        self._write(b"\xFF")
        deadline = time.monotonic() + 2.0
        ack = None
        while time.monotonic() < deadline:
            state = self.cache.get_sync(command.request_id)
            if state.get("ack_count") is not None:
                ack = state["ack_count"]
                break
            if state.get("state") in {"success", "failed"}:
                return
            time.sleep(0.03)
        if ack is None:
            self.cache.fail_sync(command.request_id, "未收到开发板 ACK")
            return

        self.cache.mark_sync_waiting_result(command.request_id)
        self._write(command.packet)
        deadline = time.monotonic() + 3.0
        while time.monotonic() < deadline:
            state = self.cache.get_sync(command.request_id)
            if state.get("state") in {"success", "failed"}:
                return
            time.sleep(0.03)
        self.cache.fail_sync(command.request_id, "等待 TIME 结果超时")

    def _simulate_sync(self, command: SyncCommand) -> None:
        time.sleep(0.15)
        self.cache.ingest_line("ACK,1")
        time.sleep(0.15)
        if len(command.packet) != 7:
            self.cache.ingest_line("TIME,INVALID,RANGE_OR_DATE")
            return
        requested = command.requested
        result = requested.strftime("%Y-%m-%d %H:%M:%S")
        self.cache.ingest_line(f"TIME,OK,{result}")

    def _simulation_loop(self) -> None:
        self._connected.set()
        self._seed_history()
        started = time.monotonic()
        cycle_second = 0

        while not self._stop.is_set():
            if cycle_second >= 120:
                cycle_second = 0

            if 58 <= cycle_second < 64:
                self._connected.clear()
                self._stop.wait(1.0)
            elif 50 <= cycle_second < 58:
                self._connected.set()
                self._sample_sequence += 1
                self.cache.ingest_line(
                    f"ERR,DHT11_READ,{self._sample_sequence}"
                )
                self._stop.wait(2.0)
            else:
                self._connected.set()
                elapsed = time.monotonic() - started
                temperature = (
                    21.4
                    + math.sin(elapsed / 8.0) * 1.2
                    + math.sin(elapsed / 2.7) * 0.18
                )
                humidity = (
                    58.0
                    + math.sin(elapsed / 10.0 + 1.1) * 6.5
                    + math.cos(elapsed / 3.4) * 1.1
                )
                self._sample_sequence += 1
                self.cache.ingest_line(
                    "ENV,"
                    f"{self._sample_sequence},"
                    f"{temperature:.1f},{humidity:.1f},OK"
                )
                self._stop.wait(2.0)

            cycle_second += 2

    def _seed_history(self) -> None:
        import random

        generator = random.Random(20261201)
        for offset in range(35, 0, -1):
            self._sample_sequence += 1
            temperature = 20.2 + math.sin(offset / 5.5) * 3.0
            humidity = 62.0 + math.cos(offset / 6.2) * 8.0
            if offset in {31, 20, 8}:
                temperature += generator.uniform(-2.5, 2.5)
                humidity += generator.uniform(-4.0, 4.0)
            self.cache.ingest_line(
                "ENV,"
                f"{self._sample_sequence},"
                f"{temperature:.1f},{humidity:.1f},OK"
            )
            time.sleep(0.002)
