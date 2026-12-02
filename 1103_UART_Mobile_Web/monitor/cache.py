from __future__ import annotations

from collections import deque
from datetime import datetime
import threading
import time
from typing import Any, Callable

from .protocol import ProtocolError, ProtocolMessage, parse_line


DATA_STALE_AFTER_SECONDS = 7
HISTORY_LIMIT = 180


def _format_epoch(epoch: float) -> str:
    return datetime.fromtimestamp(epoch).strftime("%Y-%m-%d %H:%M:%S")


class TelemetryCache:
    """Thread-safe latest-value cache. Web requests never read the serial port."""

    def __init__(
        self,
        now: Callable[[], float] | None = None,
        history_limit: int = HISTORY_LIMIT,
    ) -> None:
        self._now = now or time.time
        self._lock = threading.RLock()
        self._history: deque[dict[str, Any]] = deque(maxlen=history_limit)
        self._latest: dict[str, Any] | None = None
        self._latest_epoch: float | None = None
        self._sensor_error = False
        self._last_error: dict[str, Any] | None = None
        self._last_ack: dict[str, Any] | None = None
        self._last_time_result: dict[str, Any] | None = None
        self._sync_counter = 0
        self._sync: dict[str, Any] = {
            "id": 0,
            "state": "idle",
            "queued_at": None,
            "completed_at": None,
            "ack_count": None,
            "result": None,
            "error": None,
            "requested_datetime": None,
        }

    def ingest_line(self, line: str) -> ProtocolMessage:
        message = parse_line(line)
        self.ingest(message)
        return message

    def ingest(self, message: ProtocolMessage) -> None:
        now = self._now()
        with self._lock:
            if message.kind == "ENV":
                value = message.value
                sequence = int(value["sequence"])
                if (
                    self._latest is not None
                    and self._latest["sequence"] > sequence
                    and self._latest["sequence"] - sequence > 5
                ):
                    self._history.clear()

                record = {
                    "sequence": sequence,
                    "temperature": float(value["temperature"]),
                    "humidity": float(value["humidity"]),
                    "received_at": _format_epoch(now),
                    "received_epoch": now,
                }
                self._latest = record
                self._latest_epoch = now
                self._sensor_error = value["status"] == "WARN"
                self._last_error = None
                self._history.append(record)

            elif message.kind == "ERR":
                self._sensor_error = True
                self._last_error = {
                    "code": message.value["code"],
                    "detail": message.value["detail"],
                    "received_at": _format_epoch(now),
                    "received_epoch": now,
                }

            elif message.kind == "ACK":
                self._last_ack = {
                    "count": int(message.value["count"]),
                    "received_at": _format_epoch(now),
                    "received_epoch": now,
                }
                if self._sync["state"] in {
                    "queued",
                    "waiting_ack",
                    "waiting_result",
                }:
                    self._sync["ack_count"] = int(message.value["count"])
                    self._sync["state"] = "waiting_result"

            elif message.kind == "TIME":
                value = message.value
                parsed_datetime = value["datetime"]
                self._last_time_result = {
                    "result": value["result"],
                    "detail": value["detail"],
                    "datetime": (
                        parsed_datetime.strftime("%Y-%m-%d %H:%M:%S")
                        if parsed_datetime is not None
                        else None
                    ),
                    "received_at": _format_epoch(now),
                }
                if self._sync["state"] in {
                    "queued",
                    "waiting_ack",
                    "waiting_result",
                }:
                    if value["result"] == "OK":
                        self._sync["state"] = "success"
                        self._sync["result"] = parsed_datetime.strftime(
                            "%Y-%m-%d %H:%M:%S"
                        )
                        self._sync["error"] = None
                    else:
                        self._sync["state"] = "failed"
                        self._sync["result"] = None
                        self._sync["error"] = (
                            value["detail"] or "开发板拒绝该时间"
                        )
                    self._sync["completed_at"] = _format_epoch(now)

    def queue_sync(self, requested: datetime) -> int:
        with self._lock:
            self._sync_counter += 1
            self._sync = {
                "id": self._sync_counter,
                "state": "queued",
                "queued_at": _format_epoch(self._now()),
                "completed_at": None,
                "ack_count": None,
                "result": None,
                "error": None,
                "requested_datetime": requested.strftime("%Y-%m-%d %H:%M:%S"),
            }
            return self._sync_counter

    def mark_sync_waiting_ack(self, request_id: int) -> None:
        with self._lock:
            if self._sync["id"] == request_id:
                self._sync["state"] = "waiting_ack"

    def mark_sync_waiting_result(self, request_id: int) -> None:
        with self._lock:
            if self._sync["id"] == request_id:
                self._sync["state"] = "waiting_result"

    def fail_sync(self, request_id: int, error: str) -> None:
        with self._lock:
            if self._sync["id"] != request_id:
                return
            if self._sync["state"] == "success":
                return
            self._sync["state"] = "failed"
            self._sync["error"] = error
            self._sync["completed_at"] = _format_epoch(self._now())

    def get_sync(self, request_id: int) -> dict[str, Any]:
        with self._lock:
            if self._sync["id"] == request_id:
                return dict(self._sync)
            return {}

    def snapshot(
        self,
        *,
        serial_connected: bool,
        serial_mode: str,
        serial_detail: dict[str, Any],
    ) -> dict[str, Any]:
        now = self._now()
        with self._lock:
            latest = dict(self._latest) if self._latest else None
            history = [
                {
                    "sequence": item["sequence"],
                    "temperature": item["temperature"],
                    "humidity": item["humidity"],
                    "received_at": item["received_at"],
                }
                for item in self._history
            ]
            age_seconds = (
                max(0.0, now - self._latest_epoch)
                if self._latest_epoch is not None
                else None
            )

            if not serial_connected:
                state = "disconnected"
                label = "开发板已断开"
            elif latest is None:
                state = "waiting"
                label = "等待首个样本"
            elif age_seconds is not None and age_seconds > DATA_STALE_AFTER_SECONDS:
                state = "stale"
                label = "数据已过期"
            elif self._sensor_error:
                state = "error"
                label = "传感器采集失败"
            else:
                state = "ok"
                label = "采集正常"

            temperatures = [item["temperature"] for item in history]
            humidities = [item["humidity"] for item in history]
            ranges = {
                "temperature_min": min(temperatures) if temperatures else None,
                "temperature_max": max(temperatures) if temperatures else None,
                "humidity_min": min(humidities) if humidities else None,
                "humidity_max": max(humidities) if humidities else None,
            }

            if latest is not None:
                latest = dict(latest)
                latest.pop("received_epoch", None)

            return {
                "generated_at": _format_epoch(now),
                "status": {
                    "state": state,
                    "label": label,
                    "age_seconds": (
                        int(age_seconds) if age_seconds is not None else None
                    ),
                    "stale_after_seconds": DATA_STALE_AFTER_SECONDS,
                },
                "latest": latest,
                "history": history,
                "ranges": ranges,
                "last_error": dict(self._last_error) if self._last_error else None,
                "last_ack": dict(self._last_ack) if self._last_ack else None,
                "last_time_result": (
                    dict(self._last_time_result)
                    if self._last_time_result
                    else None
                ),
                "sync": dict(self._sync),
                "serial": {
                    "connected": serial_connected,
                    "mode": serial_mode,
                    **serial_detail,
                },
            }
