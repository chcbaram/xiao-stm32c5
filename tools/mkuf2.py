#!/usr/bin/env python3
"""bin → UF2 변환, 그리고 TinyUF2 드라이브(XIAOC5BOOT)에 복사.

XIAO STM32C5 의 TinyUF2 는 family 0x00C5C5C5 블록만 받는다.
TinyUF2 영역(0x0800_0000 ~ 0x0800_7FFF)에 걸치는 이미지는 만들지 않는다.

  python3 tools/mkuf2.py build/stm32c5-fw.bin --addr 0x08008000 -o build/stm32c5-fw.uf2
  python3 tools/mkuf2.py build/stm32c5-fw.bin --addr 0x08008000 -o build/stm32c5-fw.uf2 --deploy

드라이브가 없으면 보드의 CDC 1 에 1200 bps 터치를 해서 TinyUF2 로 보낸다 (44, pyserial 이 있을 때).
리셋 버튼 두 번은 보드가 응답하지 않을 때만 필요하다. 터치를 끄려면 --no-touch.

표준 라이브러리만 쓴다 (터치만 pyserial).
"""

from __future__ import annotations

import argparse
import os
import shutil
import struct
import sys
import time
from pathlib import Path

UF2_MAGIC_START0 = 0x0A324655  # "UF2\n"
UF2_MAGIC_START1 = 0x9E5D5157
UF2_MAGIC_END = 0x0AB16F30
UF2_FLAG_FAMILY_ID = 0x00002000

FAMILY_ID = 0x00C5C5C5  # Seeed XIAO STM32C5 TinyUF2 (CURRENT.UF2 에서 확인, 2026-12-12)
PAYLOAD = 256

FLASH_BEGIN = 0x08000000
FLASH_END = 0x08100000  # 1 MB
PROTECT_BEGIN = 0x08000000  # TinyUF2 — 절대 쓰지 않는다
PROTECT_END = 0x08008000

DRIVE_NAME = "XIAOC5BOOT"
INFO_FILE = "INFO_UF2.TXT"


def make_uf2(data: bytes, addr: int) -> bytes:
    # 256 B 블록 단위로 맞춘다 (남는 곳은 0xFF = 지운 플래시)
    if len(data) % PAYLOAD:
        data += b"\xff" * (PAYLOAD - len(data) % PAYLOAD)
    nblocks = len(data) // PAYLOAD
    out = bytearray()
    for i in range(nblocks):
        chunk = data[i * PAYLOAD:(i + 1) * PAYLOAD]
        hdr = struct.pack(
            "<8I",
            UF2_MAGIC_START0,
            UF2_MAGIC_START1,
            UF2_FLAG_FAMILY_ID,
            addr + i * PAYLOAD,
            PAYLOAD,
            i,
            nblocks,
            FAMILY_ID,
        )
        block = hdr + chunk + b"\x00" * (476 - PAYLOAD) + struct.pack("<I", UF2_MAGIC_END)
        assert len(block) == 512
        out += block
    return bytes(out)


def check_range(addr: int, size: int) -> None:
    end = addr + size
    if addr % PAYLOAD:
        sys.exit(f"error: 주소 0x{addr:08X} 가 256 B 경계가 아니다")
    if addr < FLASH_BEGIN or end > FLASH_END:
        sys.exit(f"error: 0x{addr:08X}~0x{end:08X} 가 내장 플래시 밖이다")
    if addr < PROTECT_END and end > PROTECT_BEGIN:
        sys.exit(f"error: 0x{addr:08X}~0x{end:08X} 가 TinyUF2 영역(0x08000000~0x08007FFF)에 걸친다. 만들지 않는다")


def find_drive() -> Path | None:
    cands = []
    if sys.platform == "darwin":
        cands.append(Path("/Volumes") / DRIVE_NAME)
    elif sys.platform.startswith("linux"):
        user = os.environ.get("USER", "")
        cands += [Path("/media") / user / DRIVE_NAME, Path("/run/media") / user / DRIVE_NAME, Path("/mnt") / DRIVE_NAME]
    elif sys.platform == "win32":
        for letter in "DEFGHIJKLMNOPQRSTUVWXYZ":
            cands.append(Path(f"{letter}:/"))
    for p in cands:
        info = p / INFO_FILE
        if info.is_file():
            try:
                if "XIAO C5" in info.read_text(errors="ignore") or p.name == DRIVE_NAME:
                    return p
            except OSError:
                pass
    return None


BOARD_VID, BOARD_PID = 0xCAFE, 0x40C5   # 우리 앱 · 부트로더 (22)


def touch_1200() -> bool:
    """보드의 CDC 1 (번호가 큰 쪽)을 1200 bps 로 열었다 닫는다 → 보드가 TinyUF2 드라이브로 리셋한다 (44)."""
    try:
        import serial
        import serial.tools.list_ports
    except ImportError:
        print(f"touch : pyserial 이 없어 건너뛴다 ({sys.executable})")
        return False
    ports = sorted(p.device for p in serial.tools.list_ports.comports()
                   if p.vid == BOARD_VID and p.pid == BOARD_PID)
    if not ports:
        print("touch : 보드 포트(CAFE:40C5)가 없다")
        return False
    port = ports[-1]
    try:
        serial.Serial(port, 1200).close()
    except (OSError, serial.SerialException) as e:
        print(f"touch : {port} 열기 실패 ({e})")
        return False
    print(f"touch : {port} 1200 bps → TinyUF2")
    return True


def deploy(uf2_path: Path, wait: float, touch: bool = True) -> None:
    drive = find_drive()
    if drive is None and touch:
        touch_1200()
    t0 = time.time()
    while drive is None and time.time() - t0 < wait:
        time.sleep(0.5)
        drive = find_drive()
    if drive is None:
        sys.exit(f"error: {DRIVE_NAME} 드라이브가 없다. 리셋 버튼을 빠르게 두 번 눌러 TinyUF2 로 들어간다")
    info = (drive / INFO_FILE).read_text(errors="ignore").strip().replace("\n", " | ")
    print(f"drive : {drive}  ({info})")
    dst = drive / uf2_path.name
    # 복사가 끝나면 TinyUF2 가 기록하고 리셋하면서 드라이브가 사라진다
    try:
        shutil.copyfile(uf2_path, dst)
    except OSError as e:
        # 드라이브가 먼저 사라지면서 나는 오류는 정상일 수 있다
        print(f"note  : copy ended with {e!r} (드라이브가 먼저 내려간 경우)")
    print(f"copied: {uf2_path.name} -> {dst}")


def main() -> None:
    ap = argparse.ArgumentParser(description="bin → UF2 (XIAO STM32C5 TinyUF2)")
    ap.add_argument("bin", type=Path)
    ap.add_argument("--addr", type=lambda s: int(s, 0), required=True, help="기록 주소 (예: 0x08008000)")
    ap.add_argument("-o", "--output", type=Path)
    ap.add_argument("--deploy", action="store_true", help=f"{DRIVE_NAME} 드라이브에 복사")
    ap.add_argument("--wait", type=float, default=0, help="드라이브가 뜰 때까지 기다릴 초")
    ap.add_argument("--no-touch", action="store_true", help="드라이브가 없을 때 1200 bps 터치를 하지 않는다")
    args = ap.parse_args()

    data = args.bin.read_bytes()
    check_range(args.addr, len(data))
    uf2 = make_uf2(data, args.addr)
    out = args.output or args.bin.with_suffix(".uf2")
    out.write_bytes(uf2)
    end = args.addr + len(data)
    print(f"uf2   : {out}  0x{args.addr:08X}~0x{end:08X} ({len(data)} B, {len(uf2) // 512} blocks, family 0x{FAMILY_ID:08X})")

    if args.deploy:
        deploy(out, args.wait, touch=not args.no_touch)


if __name__ == "__main__":
    main()
