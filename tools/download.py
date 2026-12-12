#!/usr/bin/env python3
"""USB CDC 1 로 앱을 내려받는다 (docs/40 5절).

  주 경로 (46)   앱이 돌고 있으면 앱에 보낸다. 앱은 외부 플래시 새 이미지 슬롯에 받고(앱은 계속 돈다)
                 RESET 뒤 부트로더가 지금 앱을 백업하고 옮긴다. 옛 앱(FW_BEGIN 을 모름)이면 예비 경로로
  예비 경로 (43) 부트로더가 내장 플래시에 바로 받는다. 앱이 없을 때, --direct

  python3 tools/download.py                 # firmware/stm32c5-fw/build/stm32c5-fw.bin
  python3 tools/download.py app.bin --port /dev/cu.usbmodemXXXX3
  python3 tools/download.py --info          # 붙어서 INFO · VERSION 만 보여 준다
  python3 tools/download.py --list          # 보이는 포트
  python3 tools/download.py --direct        # 앱이 돌고 있어도 부트로더로 바로 받는다 (43)
  python3 tools/download.py --no-jump       # 주 경로: 슬롯에 받고 READY 로 두기만 (다음 리셋에 옮긴다)

  1. CDC 1 (XIAO-C5 DATA) 에 INFO. 앱이 돌고 있으면 FW_UPDATE → 앱이 부팅 요청을 남기고 리셋
     → TinyUF2 를 지나 부트로더가 머문다. 포트가 사라졌다 다시 나타나기를 기다려 다시 붙는다
  2. FW_BEGIN (TAG 를 먼저 지운다) → FW_ERASE → FW_WRITE 1008 B 씩 → FW_END (부트로더가 TAG 를 쓴다)
  3. END 의 CRC 를 PC 계산과 비교 → FW_VERIFY → FW_JUMP (--no-jump 면 부트로더에 머문다)

  bin 은 TAG 가 없는 앱 bin 이다 (0x0801_A000 부터). TAG 는 부트로더가 만든다.
  baram-term 은 CDC 0 (CLI) 을 쥐므로 놓을 필요가 없다. cdc_log.py 가 CDC 1 을 열고 있으면 닫는다.

  FRDM-IMXRT1186 tools/download.py 를 USB CDC 에 맞췄다 (보율 · CM7 · DATA 대상은 뺐다). 필요 : pyserial
"""
import argparse
import os
import struct
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from cmdproto import *   # noqa: E402,F403

try:
  import serial
  import serial.tools.list_ports
except ImportError:
  sys.exit("pyserial 이 필요합니다: pip3 install pyserial")

REPO_DIR      = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
DEF_FW        = os.path.join(REPO_DIR, "firmware", "stm32c5-fw", "build", "stm32c5-fw.bin")
VID, PID      = 0xCAFE, 0x40C5
DATA_ITF_NAME = "XIAO-C5 DATA"
CHUNK         = 1008               # cmd 데이터 최대 1024 B - offset 4 B, 16 B 단위 (쿼드워드)
VER_OFFSET    = 0x400              # bin 안 firm_ver_t 자리
VER_MAGIC     = 0x56455220         # "VER "


def board_ports():
  ports = [p for p in serial.tools.list_ports.comports() if p.vid == VID and p.pid == PID]
  return sorted(ports, key=lambda p: p.device)


def find_data_port():
  ports = board_ports()
  for p in ports:  # 인터페이스 이름이 보이면 그것으로 (Linux · Windows)
    if DATA_ITF_NAME in (p.interface or "") or DATA_ITF_NAME in (p.description or ""):
      return p.device
  # macOS 는 인터페이스 이름을 주지 않는다. 같은 보드에서 번호가 큰 쪽이 CDC 1 (…1 = CLI, …3 = DATA)
  if len(ports) >= 2:
    return ports[1].device
  return None


def wait_port(port, present, timeout):
  t0 = time.time()
  while time.time() - t0 < timeout:
    if (os.path.exists(port) if os.name != "nt" else
        any(p.device == port for p in serial.tools.list_ports.comports())) == present:
      return True
    time.sleep(0.1)
  return False


class Board:
  def __init__(self, port, verbose):
    self.port    = port
    self.verbose = verbose
    self.ser     = None
    self.ch      = None
    self.log_buf = ""

  def open(self, retry_s=5.0):
    t0 = time.time()
    while True:
      try:
        self.ser = serial.Serial(self.port, 115200, timeout=0.05)
        break
      except serial.SerialException:
        if time.time() - t0 > retry_s:
          raise
        time.sleep(0.2)
    self.ch = CmdChannel(SerialTransport(self.ser), on_log=self.on_log if self.verbose else None)

  def on_log(self, text):
    # LOG 패킷은 줄 중간에서 잘려 온다. 줄이 끝날 때까지 모았다가 찍는다
    self.log_buf += text
    while "\n" in self.log_buf:
      line, self.log_buf = self.log_buf.split("\n", 1)
      if line.strip():
        print("  | " + line)

  def close(self):
    if self.ser:
      self.ser.close()
      self.ser = None

  def request(self, cmd, data=b"", timeout=3.0):
    return self.ch.request(cmd, data, timeout=timeout)

  def request_ok(self, cmd, data=b"", timeout=3.0, what=""):
    r = self.request(cmd, data, timeout=timeout)
    if r["err"]:
      sys.exit(f"{what or hex(cmd)} 실패 err={err_str(r['err'])}")
    return r

  def info(self, timeout=2.0):
    return parse_info(self.request_ok(BOOT_CMD_INFO, timeout=timeout, what="INFO")["data"])


def print_version(b):
  v = parse_version(b.request_ok(BOOT_CMD_VERSION, what="VERSION")["data"])
  if v["img_type"] == 0:
    print("현재 앱   : 없음")
  else:
    print(f"현재 앱   : {v['name']} {v['version']}  [{v['img_str']}] {v['fw_size']} B  crc 0x{v['fw_crc']:04X}")


def enter_boot(b):
  """앱이 돌고 있으면 FW_UPDATE 로 부트로더에 머물게 하고 다시 붙는다."""
  print("           앱이 실행 중 → FW_UPDATE → 부트로더로")
  t0 = time.time()
  b.request_ok(BOOT_CMD_FW_UPDATE, what="FW_UPDATE")
  b.close()
  if not wait_port(b.port, False, 5.0):
    sys.exit("포트가 사라지지 않았다 (리셋되지 않았다)")
  if not wait_port(b.port, True, 20.0):
    sys.exit("포트가 다시 나타나지 않았다")
  b.open()
  info = b.info(timeout=3.0)
  print(f"다시 연결 : {info['name']} {info['version']}  [{info['mode_str']}]  ({time.time()-t0:.1f}s)")
  if info["mode"] != DEV_MODE_BOOT:
    sys.exit("부트로더로 넘어가지 않았다")
  return info


def download(b, image, stage=False):
  print_version(b)

  t0 = time.time()
  r = b.request(BOOT_CMD_FW_BEGIN, struct.pack("<IB", len(image), TARGET_FW))
  if stage and r["err"] == ERR_CMD_NO_CMD:
    return False                        # 옛 앱: 주 경로를 모른다
  if r["err"]:
    sys.exit(f"BEGIN 실패 err={err_str(r['err'])}")
  print(f"  시작   {time.time()-t0:6.2f}s  ({'상태 RECEIVING' if stage else 'TAG 지움'})")

  t0 = time.time()
  b.request_ok(BOOT_CMD_FW_ERASE, timeout=30.0, what="ERASE")
  print(f"  지우기 {time.time()-t0:6.2f}s")

  t0 = time.time()
  worst = 0.0
  for off in range(0, len(image), CHUNK):
    t1 = time.time()
    r  = b.request(BOOT_CMD_FW_WRITE, struct.pack("<I", off) + image[off:off+CHUNK], timeout=3.0)
    worst = max(worst, time.time() - t1)
    if r["err"]:
      sys.exit(f"\nWRITE off=0x{off:X} 실패 err={err_str(r['err'])}")
    if (off // CHUNK) % 8 == 0:
      print(f"\r  쓰기   {off*100//len(image):3d}%", end="", flush=True)
  dt = time.time() - t0
  print(f"\r  쓰기   {dt:6.2f}s  ({len(image)/dt/1024:.1f} KB/s, 조각 최대 {worst*1000:.0f} ms)")

  t0 = time.time()
  r = b.request_ok(BOOT_CMD_FW_END, timeout=10.0, what="END")
  size, crc = struct.unpack("<II", r["data"][:8])
  host_crc = crc16(image[:size])
  ok = (crc == host_crc)
  print(f"  확인   {time.time()-t0:6.2f}s  {size} B  crc 0x{crc:04X} (PC 0x{host_crc:04X}) {'OK' if ok else 'FAIL'}")
  if not ok:
    sys.exit("CRC 가 다르다")

  r = b.request(BOOT_CMD_FW_VERIFY, timeout=5.0)
  img = r["data"][0] if r["data"] else 0
  if stage:
    print(f"  판정   {'READY (슬롯 CRC OK)' if r['err'] == 0 else 'FAIL'}")
  else:
    print(f"  판정   {IMG_TYPE[img] if img < len(IMG_TYPE) else '?'}")
  if r["err"]:
    sys.exit(f"VERIFY 실패 err={err_str(r['err'])}")
  return True


def apply_stage(b, image):
  """RESET → 부트로더가 백업 · 옮기기 → 새 앱이 뜨기를 기다려 판을 본다."""
  want = image[VER_OFFSET+4:VER_OFFSET+4+32].split(b"\0")[0].decode(errors="replace")
  t0 = time.time()
  b.request_ok(BOOT_CMD_RESET, what="RESET")
  b.close()
  if not wait_port(b.port, False, 5.0):
    sys.exit("포트가 사라지지 않았다 (리셋되지 않았다)")
  if not wait_port(b.port, True, 30.0):
    sys.exit("포트가 다시 나타나지 않았다")
  b.open()
  info = b.info(timeout=3.0)
  ok = info["mode"] != DEV_MODE_BOOT and info["version"] == want
  print(f"다시 연결 : {info['name']} {info['version']}  [{info['mode_str']}]  ({time.time()-t0:.1f}s) {'OK' if ok else 'FAIL (want ' + want + ')'}")
  if not ok:
    sys.exit("새 앱으로 바뀌지 않았다. 앱 CLI `upd info` 로 last 를 본다")


def main():
  ap = argparse.ArgumentParser(description="USB CDC 1 로 앱 내려받기 (부트로더 예비 경로)")
  ap.add_argument("binary", nargs="?", default=DEF_FW, help="앱 bin (TAG 없음). 기본: firmware/stm32c5-fw/build/stm32c5-fw.bin")
  ap.add_argument("--port", help="CDC 1 포트. 없으면 VID:PID CAFE:40C5 의 DATA 인터페이스")
  ap.add_argument("--info", action="store_true", help="INFO · VERSION 만 보여 준다")
  ap.add_argument("--no-jump", action="store_true", help="예비 경로: 부트로더에 머문다. 주 경로: 슬롯에 받고 리셋하지 않는다")
  ap.add_argument("--direct", action="store_true", help="앱이 돌고 있어도 부트로더로 바로 받는다 (예비 경로, 43)")
  ap.add_argument("-v", "--verbose", action="store_true", help="보드의 LOG 패킷도 찍는다")
  ap.add_argument("--list", action="store_true", help="보이는 포트")
  args = ap.parse_args()

  sys.stdout.reconfigure(line_buffering=True)

  if args.list:
    auto = find_data_port()
    for p in serial.tools.list_ports.comports():
      vid = f"{p.vid:04X}:{p.pid:04X}" if p.vid is not None else "----:----"
      print(f"{'*' if p.device == auto else ' '} {p.device:<32} {vid}  {p.interface or p.description or ''}")
    return

  image = None
  if not args.info:
    if not os.path.isfile(args.binary):
      sys.exit(f"bin 이 없다: {args.binary}")
    image = open(args.binary, "rb").read()
    magic, = struct.unpack_from("<I", image, VER_OFFSET) if len(image) > VER_OFFSET + 4 else (0,)
    if magic != VER_MAGIC:
      sys.exit("bin 의 +0x400 에 firm_ver_t 가 없다 (앱 bin 이 아니거나 TAG 가 붙은 -tag.bin)")
    addr, = struct.unpack_from("<I", image, VER_OFFSET + 4 + 32 + 32)
    if addr != 0x0801A000:
      sys.exit(f"앱 링크 주소가 0x{addr:08X} 다. 0x0801A000 이어야 한다")

  port = args.port or find_data_port()
  if not port:
    sys.exit("보드 포트(CAFE:40C5 DATA)를 찾지 못했다. --port 로 줄 것")

  b = Board(port, args.verbose)
  b.open()
  try:
    t_all = time.time()
    info = b.info()
    print(f"연결      : {port}  {info['name']} {info['version']}  [{info['mode_str']}]")

    if args.info:
      print_version(b)
      print(f"           boot 0x{info['boot_addr']:08X}  tag 0x{info['firm_addr']:08X}  app 0x{info['firm_vec_addr']:08X}"
            f"  max {info['max_fw_size']//1024} KB  cmd_ver {info['cmd_ver']}")
      return

    if len(image) > info["max_fw_size"]:
      sys.exit(f"bin 이 {len(image)} B 다. 최대 {info['max_fw_size']} B")

    if info["mode"] != DEV_MODE_BOOT and not args.direct:
      print(f"보낼 것   : {os.path.basename(args.binary)}  {len(image)} B -> 외부 플래시 새 이미지 슬롯 (주 경로)")
      if download(b, image, stage=True):
        if args.no_jump:
          print("실행      : READY 로 둔다. 다음 리셋에 부트로더가 옮긴다")
        else:
          apply_stage(b, image)
        print(f"합계      : {time.time()-t_all:.2f}s")
        return
      print("           앱이 주 경로를 모른다 → 예비 경로")

    if info["mode"] != DEV_MODE_BOOT:
      info = enter_boot(b)

    print(f"보낼 것   : {os.path.basename(args.binary)}  {len(image)} B -> 0x{info['firm_vec_addr']:08X}")
    download(b, image)

    if not args.no_jump:
      r = b.request(BOOT_CMD_FW_JUMP, timeout=2.0)
      print("실행      : 앱으로 점프" if r["err"] == 0 else f"실행      : 실패 err={err_str(r['err'])}")
    print(f"합계      : {time.time()-t_all:.2f}s")
  finally:
    b.close()


if __name__ == "__main__":
  main()
