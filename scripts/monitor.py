#!/usr/bin/env python3
"""ATOM Lite（vo-braille）のシリアルポートを開いたまま保持し、受信行を時刻付きでファイルへ追記する。

- VoiceOver から送られてきた点字（cells ... の行）は、日本語かなにデコードした `braille <文字列>` 行として記録する。
- このプロセスが HUPCL を外してポートを開き続けている間、別プロセスから
  `printf 'press lspace+dot4\n' > /dev/cu.usbserial-XXXX`
  のように書き込んでも DTR が落ちず、ATOM Lite は再起動しない。

使い方:
  python3 -I scripts/monitor.py <出力ログファイル> [シリアルポート]
"""

import glob
import os
import select
import sys
import termios
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from braille import decode_hex  # noqa: E402


def open_port(path):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    attrs[0] = attrs[1] = attrs[3] = 0
    # 重要: HUPCL を外してクローズ時の DTR 低下（ESP32 のリセット）を防ぐ。
    attrs[2] = (
        attrs[2] & ~(termios.CSIZE | termios.PARENB | termios.CSTOPB | termios.HUPCL)
    ) | termios.CS8 | termios.CREAD | termios.CLOCAL
    attrs[4] = attrs[5] = termios.B115200
    termios.tcsetattr(fd, termios.TCSANOW, attrs)
    return fd


def resolve_port():
    if len(sys.argv) > 2:
        return sys.argv[2]
    env_port = os.environ.get("VO_PORT")
    if env_port:
        return env_port
    ports = sorted(glob.glob("/dev/cu.usbserial-*"))
    if len(ports) != 1:
        sys.exit(f"シリアルポートを 1 つに特定できません: {ports}")
    return ports[0]


def main():
    if len(sys.argv) < 2:
        sys.exit("使い方: monitor.py <出力ログファイル> [シリアルポート]")
    out = sys.argv[1]
    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    fd = open_port(resolve_port())
    buffer = b""
    with open(out, "a", buffering=1) as log:
        while True:
            ready, _, _ = select.select([fd], [], [], 0.2)
            if not ready:
                continue
            buffer += os.read(fd, 1024)
            while b"\n" in buffer:
                raw, buffer = buffer.split(b"\n", 1)
                line = raw.decode(errors="replace").strip(" \r\x00")
                if not line:
                    continue
                stamp = time.strftime("%H:%M:%S") + f".{int(time.time() * 1000) % 1000:03d}"
                if line.startswith("cells "):
                    hex_cells = line.split()[1]
                    log.write(f"{stamp} braille {decode_hex(hex_cells)}\n")
                else:
                    log.write(f"{stamp} {line}\n")


if __name__ == "__main__":
    main()
