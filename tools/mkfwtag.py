#!/usr/bin/env python3
"""
앱 bin 앞에 TAG 페이지(8 KB)를 붙인다 (firmware/docs/42-app-jump.md).

    python3 tools/mkfwtag.py build/stm32c5-fw.bin
      → build/stm32c5-fw-tag.bin   (0x0801_8000 에 쓴다: TAG 8 KB + 앱 0x0801_A000 ~)

부트로더(stm32c5-boot)는 TAG 가 맞을 때만 앱으로 점프한다. 43 의 USB 다운로드에서는
부트로더가 TAG 를 쓰지만, UF2 로 쓸 때는 이 스크립트가 같은 형식으로 만든다.
FRDM-IMXRT1186 rt1180-fw/tools/mkfwtag.py 를 이 보드에 맞게 고쳤다:
  - TAG 크기 4 KB → 8 KB (내장 플래시 페이지)
  - fw_addr 는 TAG 에서의 거리가 아니라 앱의 절대 주소 (0x0801_A000)

  firm_tag_t { magic "TAG ", fw_addr, fw_size, fw_crc, tag_crc }
    fw_crc  : 벡터부터 fw_size 바이트의 CRC-16
    tag_crc : 앞 16 바이트의 CRC-16
  fw_size 는 이미지 안 firm_ver_t.firm_size(링커 값)를 쓴다. 없으면 bin 크기.

표준 라이브러리만 쓴다.
"""
import argparse
import os
import struct
import sys

TAG_MAGIC    = 0x54414720     # "TAG "
VER_MAGIC    = 0x56455220     # "VER "
TAG_SIZE     = 0x2000         # 내장 플래시 페이지 8 KB
VER_OFFSET   = 0x400          # 벡터 테이블 바로 뒤 (링커 .version)
VER_ADDR_OFF = VER_OFFSET + 4 + 32 + 32     # firm_ver_t.firm_addr
VER_SIZE_OFF = VER_ADDR_OFF + 4             # firm_ver_t.firm_size


#-- 펌웨어 util_core.c 의 utilCalcCRC 와 같다 (CRC-16, poly 0x8005, MSB first, 초기값 0)
def _crc_table():
  table = []
  for i in range(256):
    crc = i << 8
    for _ in range(8):
      crc = ((crc << 1) ^ 0x8005) if (crc & 0x8000) else (crc << 1)
    table.append(crc & 0xFFFF)
  return table

_CRC_TABLE = _crc_table()


def crc16(data, crc=0):
  for b in data:
    crc = ((crc << 8) ^ _CRC_TABLE[((crc >> 8) ^ b) & 0xFF]) & 0xFFFF
  return crc


def make_tag(image, fw_addr):
  """TAG 페이지(TAG_SIZE 바이트, 나머지 0xFF)와 fw_size · crc 를 돌려준다."""
  size = len(image)
  if len(image) >= VER_SIZE_OFF + 4:
    magic,     = struct.unpack_from("<I", image, VER_OFFSET)
    firm_addr, = struct.unpack_from("<I", image, VER_ADDR_OFF)
    firm_size, = struct.unpack_from("<I", image, VER_SIZE_OFF)
    if magic != VER_MAGIC:
      sys.exit("mkfwtag: firm_ver_t 가 없다 (+0x400 의 magic 이 'VER ' 가 아니다)")
    if firm_addr != fw_addr:
      sys.exit(f"mkfwtag: firm_ver_t.firm_addr 0x{firm_addr:08X} 가 0x{fw_addr:08X} 가 아니다 (링커 주소 확인)")
    if 0 < firm_size <= len(image):
      size = firm_size

  crc  = crc16(image[:size])
  head = struct.pack("<4I", TAG_MAGIC, fw_addr, size, crc)
  tag  = head + struct.pack("<I", crc16(head))
  return tag + b"\xFF" * (TAG_SIZE - len(tag)), size, crc


def main():
  ap = argparse.ArgumentParser(description="앱 bin 앞에 TAG 페이지를 붙인다")
  ap.add_argument("bin", help="앱 .bin (벡터부터)")
  ap.add_argument("--addr", type=lambda s: int(s, 0), default=0x0801A000, help="앱 주소 (기본 0x0801A000)")
  ap.add_argument("-o", "--out", help="출력 (기본 <bin>-tag.bin)")
  args = ap.parse_args()

  with open(args.bin, "rb") as f:
    image = f.read()

  tag, size, crc = make_tag(image, args.addr)
  out = args.out or os.path.splitext(args.bin)[0] + "-tag.bin"
  with open(out, "wb") as f:
    f.write(tag + image)
  print(f"tag   : {os.path.basename(out)}  TAG 0x{args.addr - TAG_SIZE:08X} + app 0x{args.addr:08X}"
        f"  ({size} B, crc 0x{crc:04X})")


if __name__ == "__main__":
  main()
