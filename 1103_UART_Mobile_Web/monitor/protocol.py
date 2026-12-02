from __future__ import annotations

from dataclasses import dataclass
from datetime import datetime
from typing import Any


class ProtocolError(ValueError):
    """Raised when a serial line is not a complete business message."""


@dataclass(frozen=True)
class ProtocolMessage:
    kind: str
    value: Any
    raw: str


def _parse_int(value: str, field: str) -> int:
    try:
        return int(value.strip())
    except (TypeError, ValueError) as exc:
        raise ProtocolError(f"{field} is not an integer") from exc


def _parse_measurement(value: str, field: str) -> float:
    try:
        return float(value.strip())
    except (TypeError, ValueError) as exc:
        raise ProtocolError(f"{field} is not numeric") from exc


def parse_line(raw: str) -> ProtocolMessage:
    """Parse one complete newline-delimited business message."""
    line = raw.replace("\x00", "").strip("\r\n \t")
    if not line:
        raise ProtocolError("empty line")

    parts = [part.strip() for part in line.split(",")]
    kind = parts[0].upper()

    if kind == "ENV":
        if len(parts) < 4:
            raise ProtocolError("ENV requires sequence, temperature and humidity")
        sequence = _parse_int(parts[1], "sequence")
        temperature = _parse_measurement(parts[2], "temperature")
        humidity = _parse_measurement(parts[3], "humidity")
        status = parts[4].upper() if len(parts) >= 5 and parts[4] else "OK"
        if sequence < 0:
            raise ProtocolError("sequence must not be negative")
        if not -40.0 <= temperature <= 80.0:
            raise ProtocolError("temperature outside accepted range")
        if not 0.0 <= humidity <= 100.0:
            raise ProtocolError("humidity outside accepted range")
        if status not in {"OK", "WARN"}:
            raise ProtocolError("unknown ENV status")
        return ProtocolMessage(
            "ENV",
            {
                "sequence": sequence,
                "temperature": temperature,
                "humidity": humidity,
                "status": status,
            },
            line,
        )

    if kind == "ERR":
        if len(parts) < 2 or not parts[1]:
            raise ProtocolError("ERR requires an error code")
        detail = ",".join(parts[2:]) if len(parts) > 2 else ""
        return ProtocolMessage(
            "ERR",
            {"code": parts[1].upper(), "detail": detail},
            line,
        )

    if kind == "ACK":
        if len(parts) < 2:
            raise ProtocolError("ACK requires a counter")
        count = _parse_int(parts[1], "ACK counter")
        if count < 0:
            raise ProtocolError("ACK counter must not be negative")
        return ProtocolMessage("ACK", {"count": count}, line)

    if kind == "TIME":
        if len(parts) < 2:
            raise ProtocolError("TIME requires a result")
        result = parts[1].upper()
        if result not in {"OK", "INVALID"}:
            raise ProtocolError("TIME result must be OK or INVALID")
        if result == "INVALID":
            detail = ",".join(parts[2:]) if len(parts) > 2 else "INVALID"
            return ProtocolMessage(
                "TIME",
                {"result": result, "detail": detail, "datetime": None},
                line,
            )
        if len(parts) < 3:
            raise ProtocolError("TIME OK requires a date and time")
        timestamp = parts[2]
        if len(parts) >= 4 and parts[3] and ":" not in timestamp:
            timestamp = f"{timestamp} {parts[3]}"
        try:
            parsed = datetime.strptime(timestamp, "%Y-%m-%d %H:%M:%S")
        except ValueError as exc:
            raise ProtocolError("TIME datetime is not YYYY-MM-DD HH:MM:SS") from exc
        return ProtocolMessage(
            "TIME",
            {"result": result, "detail": "", "datetime": parsed},
            line,
        )

    raise ProtocolError(f"unknown business message: {kind}")
