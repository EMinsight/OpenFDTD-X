"""依存ファイル取得試験用。作業ディレクトリは起動元で作った一時領域。"""

from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path
import re
import time


DATA = bytes(range(251)) * 4096
CUT = 131071


class Handler(BaseHTTPRequestHandler):
    def log_message(self, *args):
        pass

    def do_HEAD(self):
        self.respond(False)

    def do_GET(self):
        self.respond(True)

    def respond(self, send_body):
        key = self.path.lstrip("/")
        header = self.headers.get("Range", "-")
        status, offset, length = 200, 0, len(DATA)
        match = re.fullmatch(r"bytes=(\d+)-", header)
        if key == "missing":
            status, length = 404, 0
        elif key == "busy" and self.server.busy:
            status, length = 503, 0
            if send_body:
                self.server.busy = False
        elif match and key != "ignore":
            offset = int(match[1])
            if key == "reject" or offset >= len(DATA):
                status, length = 416, 0
            else:
                status, length = 206, len(DATA) - offset

        # 初回だけ Content-Length より短い応答で接続を閉じる。
        cut = key == "drop" and send_body and self.server.drop
        if cut:
            self.server.drop = False
        with open("requests.txt", "a", encoding="ascii") as log:
            print(key, self.command, header, status, file=log)
        self.send_response(status)
        self.send_header("Accept-Ranges", "bytes")
        self.send_header("Content-Length", str(length))
        if status == 206:
            self.send_header("Content-Range", f"bytes {offset}-{len(DATA)-1}/{len(DATA)}")
        if status == 416:
            self.send_header("Content-Range", f"bytes */{len(DATA)}")
        self.end_headers()
        if send_body and length:
            try:
                self.wfile.write(DATA[offset:CUT if cut else offset + length])
            except (ConnectionResetError, BrokenPipeError, ConnectionAbortedError):
                # curl は Range 要求に 200 が返ると受信途中で切断することがある。
                pass


with HTTPServer(("127.0.0.1", 0), Handler) as server:
    server.drop = server.busy = True
    server.timeout = 1
    Path("fixture.bin").write_bytes(DATA)
    Path("prefix.bin").write_bytes(DATA[:CUT])
    Path("requests.txt").touch()
    Path("port.tmp").write_text(str(server.server_port), encoding="ascii")
    Path("port.tmp").rename("port.txt")
    # 親の異常終了時にも常駐させない。
    deadline = time.monotonic() + 300
    while time.monotonic() < deadline:
        server.handle_request()
