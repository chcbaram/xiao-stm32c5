#!/usr/bin/env python3
"""XIAO-C5 CDC 1 (DATA) 의 LOG 패킷을 글자로 풀어 찍는다 (로드맵 22, 61-device-protocol.md).

  python3 tools/cdc_log.py              # 포트를 찾아서 연다 (VID:PID CAFE:40C5 의 DATA 인터페이스)
  python3 tools/cdc_log.py -p /dev/cu.usbmodemXXXX3
  python3 tools/cdc_log.py --list       # 보이는 포트와 인터페이스 이름

패킷: 02 FD | TYPE u8 | CMD u16 | ERR u16 | LEN u16 | DATA | CHECKSUM (STX0 부터 DATA 끝까지 합의 2 의 보수)
LOG(TYPE 0x03)만 글자로 찍고, 나머지는 한 줄 요약으로 찍는다.
"""
from __future__ import annotations

import argparse
import sys
import time

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    sys.exit("pyserial 이 필요합니다: pip3 install pyserial")

VID, PID = 0xCAFE, 0x40C5
DATA_ITF_NAME = "XIAO-C5 DATA"
TYPE_NAMES = {0x00: "CMD", 0x01: "RESP", 0x02: "EVENT", 0x03: "LOG", 0x07: "STREAM"}


def board_ports():
    ports = [p for p in serial.tools.list_ports.comports() if p.vid == VID and p.pid == PID]
    return sorted(ports, key=lambda p: p.device)


def find_data_port() -> str | None:
    ports = board_ports()
    for p in ports:  # 인터페이스 이름이 보이면 그것으로 (Linux · Windows)
        if DATA_ITF_NAME in (p.interface or "") or DATA_ITF_NAME in (p.description or ""):
            return p.device
    # macOS 는 인터페이스 이름을 주지 않는다. 같은 보드에서 번호가 큰 쪽이 CDC 1 (…1 = CLI, …3 = DATA)
    if len(ports) >= 2:
        return ports[1].device
    return None


class Parser:
    def __init__(self):
        self.buf = bytearray()
        self.bad = 0
        self.out: list[tuple[int, int, int, bytes]] = []

    def feed(self, data: bytes):
        self.buf += data
        while True:
            i = self.buf.find(b"\x02\xfd")
            if i < 0:
                self.buf = self.buf[-1:] if self.buf[-1:] == b"\x02" else bytearray()
                return
            if i > 0:
                del self.buf[:i]
            if len(self.buf) < 9:
                return
            length = self.buf[7] | (self.buf[8] << 8)
            if length > 1024:
                del self.buf[:2]
                self.bad += 1
                continue
            total = 9 + length + 1
            if len(self.buf) < total:
                return
            pkt = bytes(self.buf[:total])
            if (sum(pkt[:-1]) + pkt[-1]) & 0xFF != 0:
                del self.buf[:2]
                self.bad += 1
                continue
            del self.buf[:total]
            self.out.append((pkt[2], pkt[3] | (pkt[4] << 8), pkt[5] | (pkt[6] << 8), pkt[9:9 + length]))


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("-p", "--port")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("-t", "--time", type=float, default=0, help="이 초만큼 받고 끝낸다 (0 = 계속)")
    args = ap.parse_args()

    if args.list:
        for p in serial.tools.list_ports.comports():
            mark = "*" if (p.vid, p.pid) == (VID, PID) else " "
            vp = f"{p.vid:04X}:{p.pid:04X}" if p.vid is not None else "----:----"
            print(f"{mark} {p.device:32s} {vp}  sn={p.serial_number}  itf={p.interface}  {p.description}")
        return 0

    port = args.port or find_data_port()
    if not port:
        print("XIAO-C5 DATA 포트를 찾지 못했습니다 (--list 로 확인)", file=sys.stderr)
        return 1

    print(f"# {port}", file=sys.stderr)
    ser = serial.Serial(port, 115200, timeout=0.1)
    ser.dtr = True  # 펌웨어는 DTR 로 '열렸다' 를 안다
    parser = Parser()
    t0 = time.monotonic()
    try:
        while args.time <= 0 or time.monotonic() - t0 < args.time:
            data = ser.read(4096)
            if not data:
                continue
            parser.feed(data)
            for typ, cmd, err, payload in parser.out:
                if typ == 0x03:
                    sys.stdout.write(payload.decode("utf-8", "replace"))
                else:
                    name = TYPE_NAMES.get(typ, f"0x{typ:02X}")
                    sys.stdout.write(f"[{name} cmd=0x{cmd:04X} err=0x{err:04X} len={len(payload)}]\n")
            sys.stdout.flush()
            parser.out.clear()
    except KeyboardInterrupt:
        pass
    finally:
        ser.close()
    if parser.bad:
        print(f"# bad packets: {parser.bad}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
