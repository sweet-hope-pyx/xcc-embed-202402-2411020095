from __future__ import annotations

import argparse
from datetime import datetime
import json
import mimetypes
from http import HTTPStatus
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import socket
import threading
from typing import Any
from urllib.parse import unquote, urlparse
import webbrowser

from monitor.cache import TelemetryCache
from monitor.link import SerialLink, SyncCommand


ROOT = Path(__file__).resolve().parent
WEB_ROOT = (ROOT / "web").resolve()


def local_ipv4_addresses() -> list[str]:
    addresses: set[str] = set()
    try:
        for family, _, _, _, sockaddr in socket.getaddrinfo(
            socket.gethostname(),
            None,
            socket.AF_INET,
        ):
            if family == socket.AF_INET:
                addresses.add(sockaddr[0])
    except OSError:
        pass
    return sorted(address for address in addresses if not address.startswith("127."))


class MonitorHandler(BaseHTTPRequestHandler):
    server_version = "EnvMonitor/1.0"
    cache: TelemetryCache
    link: SerialLink

    def log_message(self, fmt: str, *args: Any) -> None:
        print(
            f"[{self.log_date_time_string()}] "
            f"{self.client_address[0]} {fmt % args}"
        )

    def do_GET(self) -> None:
        path = urlparse(self.path).path
        if path == "/api/data":
            self._send_data()
            return
        if path == "/api/health":
            self._send_json(
                HTTPStatus.OK,
                {"ok": True, "time": datetime.now().isoformat(timespec="seconds")},
            )
            return
        self._serve_static(path)

    def do_POST(self) -> None:
        path = urlparse(self.path).path
        if path != "/api/sync":
            self._send_json(HTTPStatus.NOT_FOUND, {"error": "not found"})
            return

        length = int(self.headers.get("Content-Length", "0") or "0")
        if length > 0:
            self.rfile.read(min(length, 4096))

        if not self.link.is_connected():
            self._send_json(
                HTTPStatus.SERVICE_UNAVAILABLE,
                {
                    "accepted": False,
                    "message": "开发板未连接，校时请求未进入队列",
                },
            )
            return

        requested = datetime.now().replace(microsecond=0)
        packet = bytes(
            [
                (requested.year - 2000) % 100,
                requested.month,
                requested.day,
                requested.isoweekday(),
                requested.hour,
                requested.minute,
                requested.second,
            ]
        )
        request_id = self.cache.queue_sync(requested)
        queued = self.link.enqueue_sync(
            SyncCommand(
                request_id=request_id,
                packet=packet,
                requested=requested,
            )
        )
        if not queued:
            self.cache.fail_sync(request_id, "校时队列已满")
            self._send_json(
                HTTPStatus.TOO_MANY_REQUESTS,
                {
                    "accepted": False,
                    "request_id": request_id,
                    "message": "校时队列已满，请等待当前请求结束",
                },
            )
            return

        self._send_json(
            HTTPStatus.ACCEPTED,
            {
                "accepted": True,
                "request_id": request_id,
                "requested_datetime": requested.strftime("%Y-%m-%d %H:%M:%S"),
                "message": "校时请求已排队，等待开发板 ACK 和 TIME 结果",
            },
        )

    def _send_data(self) -> None:
        connected, mode, detail = self.link.status()
        self._send_json(
            HTTPStatus.OK,
            self.cache.snapshot(
                serial_connected=connected,
                serial_mode=mode,
                serial_detail=detail,
            ),
        )

    def _serve_static(self, request_path: str) -> None:
        relative = unquote(request_path).lstrip("/")
        if not relative:
            relative = "index.html"
        candidate = (WEB_ROOT / relative).resolve()
        if candidate != WEB_ROOT and WEB_ROOT not in candidate.parents:
            self._send_json(HTTPStatus.FORBIDDEN, {"error": "forbidden"})
            return
        if not candidate.is_file():
            self._send_json(HTTPStatus.NOT_FOUND, {"error": "not found"})
            return

        content = candidate.read_bytes()
        content_type = mimetypes.guess_type(candidate.name)[0] or "application/octet-stream"
        if candidate.suffix == ".js":
            content_type = "text/javascript; charset=utf-8"
        elif candidate.suffix in {".html", ".css", ".svg"}:
            content_type += "; charset=utf-8"

        self.send_response(HTTPStatus.OK)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(content)))
        self.send_header("Cache-Control", "no-cache")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(content)

    def _send_json(self, status: HTTPStatus, payload: dict[str, Any]) -> None:
        content = json.dumps(
            payload,
            ensure_ascii=False,
            separators=(",", ":"),
        ).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(content)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.end_headers()
        self.wfile.write(content)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="STM32 DHT11 serial cache and mobile web monitor"
    )
    parser.add_argument("--serial", metavar="COMx", help="e.g. COM5")
    parser.add_argument("--baudrate", type=int, default=115200)
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument(
        "--simulate",
        action="store_true",
        help="generate telemetry without hardware",
    )
    parser.add_argument(
        "--open-browser",
        action="store_true",
        help="open the local monitor page after the server starts",
    )
    return parser


def main() -> int:
    args = build_parser().parse_args()
    simulate = args.simulate or not args.serial
    cache = TelemetryCache()
    link = SerialLink(
        cache,
        port=args.serial,
        baudrate=args.baudrate,
        simulate=simulate,
    )
    MonitorHandler.cache = cache
    MonitorHandler.link = link

    link.start()
    server = ThreadingHTTPServer((args.host, args.port), MonitorHandler)
    server.daemon_threads = True
    if args.open_browser:
        page_url = f"http://127.0.0.1:{args.port}/"
        threading.Timer(1.0, webbrowser.open, args=(page_url,)).start()

    mode = "软件模拟" if simulate else f"串口 {args.serial}"
    print(f"环境监测已启动：{mode}，{args.baudrate} bps")
    print(f"电脑本机访问：http://127.0.0.1:{args.port}")
    for address in local_ipv4_addresses():
        print(f"手机访问：http://{address}:{args.port}")
    print("手机与电脑必须处于同一热点或局域网。按 Ctrl+C 停止。")

    try:
        server.serve_forever(poll_interval=0.5)
    except KeyboardInterrupt:
        print("\n正在停止...")
    finally:
        server.shutdown()
        server.server_close()
        link.stop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
