#!/usr/bin/env python3
"""ATOM Lite（vo-keyboard または monitor.py 未起動時の vo-braille）へ 1 行ずつ指示を送り、応答を表示する。

使い方:
  python3 scripts/send.py status
  python3 scripts/send.py "key vo+k" "sleep 2" "key esc"
  python3 scripts/send.py "press lspace+dot4"

注意:
- vo-braille で monitor.py を常駐させている間は、応答行を monitor.py と奪い合わないよう
  `printf 'press lspace+dot4\n' > /dev/cu.usbserial-XXXX` で片方向書き込みする。
- "sleep <秒>" は ATOM Lite には送らずホスト側で待機する。
- 環境変数 VO_PORT でポートを明示できる（省略時は /dev/cu.usbserial-* から自動選択）。
"""

import glob
import os
import select
import sys
import termios
import time


def find_port():
    port = os.environ.get("VO_PORT") or os.environ.get("VO_KEYBOARD_PORT")
    if port:
        return port
    ports = sorted(glob.glob("/dev/cu.usbserial-*"))
    if len(ports) != 1:
        sys.exit(f"シリアルポートを 1 つに特定できません: {ports}")
    return ports[0]


def open_port(path):
    fd = os.open(path, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    attrs = termios.tcgetattr(fd)
    iflag, oflag, cflag, lflag, _, _, cc = attrs
    iflag = 0
    oflag = 0
    lflag = 0
    # 重要: HUPCL を外してクローズ時の DTR 低下（ESP32 のリセット）を防ぐ。
    cflag = (
        cflag & ~(termios.CSIZE | termios.PARENB | termios.CSTOPB | termios.HUPCL)
    ) | termios.CS8 | termios.CREAD | termios.CLOCAL
    cc[termios.VMIN] = 0
    cc[termios.VTIME] = 0
    termios.tcsetattr(
        fd, termios.TCSANOW, [iflag, oflag, cflag, lflag, termios.B115200, termios.B115200, cc]
    )
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def read_reply(fd, timeout=3.0):
    buffer = b""
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        ready, _, _ = select.select([fd], [], [], 0.05)
        if not ready:
            continue
        buffer += os.read(fd, 256)
        while b"\n" in buffer:
            line, buffer = buffer.split(b"\n", 1)
            text = line.decode(errors="replace").strip()
            if text.startswith("ok") or text.startswith("err"):
                return text
            if text.startswith("ready"):
                print("(ATOM Lite が再起動しました。BLE 再接続を待ってください)", file=sys.stderr)
    return "err no reply"


def main():
    lines = sys.argv[1:] or [line for line in sys.stdin.read().splitlines()]
    fd = open_port(find_port())
    failed = False
    try:
        for line in lines:
            line = line.strip()
            if not line or line.startswith("#"):
                continue
            if line.startswith("sleep "):
                time.sleep(float(line.split()[1]))
                print(f"{line} -> ok")
                continue
            os.write(fd, (line + "\n").encode())
            reply = read_reply(fd)
            print(f"{line} -> {reply}")
            failed = failed or not reply.startswith("ok")
    finally:
        os.close(fd)
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
