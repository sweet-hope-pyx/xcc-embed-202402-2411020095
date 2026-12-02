from __future__ import annotations

from datetime import datetime
import unittest

from monitor.cache import TelemetryCache
from monitor.protocol import ProtocolError, parse_line


class MutableClock:
    def __init__(self, value: float = 1_800_000_000.0) -> None:
        self.value = value

    def __call__(self) -> float:
        return self.value


class ProtocolTests(unittest.TestCase):
    def test_complete_business_messages(self) -> None:
        env = parse_line("ENV,42,20.8,63.0,OK\r\n")
        self.assertEqual(env.kind, "ENV")
        self.assertEqual(env.value["sequence"], 42)
        self.assertAlmostEqual(env.value["temperature"], 20.8)

        error = parse_line("ERR,DHT11_READ,43")
        self.assertEqual(error.value["code"], "DHT11_READ")

        ack = parse_line("ACK,7")
        self.assertEqual(ack.value["count"], 7)

        result = parse_line("TIME,OK,2026-12-01 16:58:19")
        self.assertEqual(result.kind, "TIME")
        self.assertEqual(result.value["result"], "OK")

    def test_incomplete_or_unknown_message_is_rejected(self) -> None:
        with self.assertRaises(ProtocolError):
            parse_line("ENV,1,20")
        with self.assertRaises(ProtocolError):
            parse_line("ACK")
        with self.assertRaises(ProtocolError):
            parse_line("\x06")


class CacheTests(unittest.TestCase):
    def setUp(self) -> None:
        self.clock = MutableClock()
        self.cache = TelemetryCache(now=self.clock)

    def snapshot(self, connected: bool = True) -> dict:
        return self.cache.snapshot(
            serial_connected=connected,
            serial_mode="SIMULATION",
            serial_detail={"baudrate": 115200, "port": "SIMULATED"},
        )

    def test_latest_value_and_history_limit(self) -> None:
        for sequence in range(1, 191):
            self.cache.ingest_line(
                f"ENV,{sequence},{20 + sequence / 100:.2f},"
                f"{60 + sequence / 100:.2f},OK"
            )
        data = self.snapshot()
        self.assertEqual(data["latest"]["sequence"], 190)
        self.assertEqual(len(data["history"]), 180)
        self.assertEqual(data["history"][0]["sequence"], 11)

    def test_error_retains_last_value_then_becomes_stale(self) -> None:
        self.cache.ingest_line("ENV,9,21.5,64.2,OK")
        self.clock.value += 2
        self.cache.ingest_line("ERR,DHT11_READ,10")
        error_data = self.snapshot()
        self.assertEqual(error_data["latest"]["temperature"], 21.5)
        self.assertEqual(error_data["status"]["state"], "error")

        self.clock.value += 6
        stale_data = self.snapshot()
        self.assertEqual(stale_data["status"]["state"], "stale")
        self.assertEqual(stale_data["latest"]["sequence"], 9)

    def test_disconnect_never_displays_normal(self) -> None:
        self.cache.ingest_line("ENV,1,22.0,55.0,OK")
        disconnected = self.snapshot(connected=False)
        self.assertEqual(disconnected["status"]["state"], "disconnected")
        self.assertNotEqual(disconnected["status"]["label"], "采集正常")

    def test_ack_and_time_update_sync_state(self) -> None:
        request_id = self.cache.queue_sync(datetime(2026, 12, 1, 17, 1, 2))
        self.cache.mark_sync_waiting_ack(request_id)
        self.cache.ingest_line("ACK,3")
        self.assertEqual(
            self.cache.get_sync(request_id)["state"],
            "waiting_result",
        )
        self.cache.ingest_line("TIME,OK,2026-12-01 17:01:02")
        result = self.cache.get_sync(request_id)
        self.assertEqual(result["state"], "success")
        self.assertEqual(result["result"], "2026-12-01 17:01:02")

    def test_invalid_time_is_a_failure(self) -> None:
        request_id = self.cache.queue_sync(datetime(2026, 12, 1, 17, 1, 2))
        self.cache.ingest_line("TIME,INVALID,RANGE_OR_DATE")
        result = self.cache.get_sync(request_id)
        self.assertEqual(result["state"], "failed")
        self.assertIn("RANGE_OR_DATE", result["error"])


if __name__ == "__main__":
    unittest.main()
