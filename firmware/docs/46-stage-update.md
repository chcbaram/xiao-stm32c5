# 46. 외부 플래시 업데이트 (주 경로)

> 앱이 돌면서 새 이미지를 **외부 QSPI 플래시 슬롯**에 받는다. 받는 동안 USB 는 끊기지 않는다. 다 받으면 슬롯에 메타(`seq`)와 **TAG** 를 쓰고, PC 의 `RESET` 에 rtc 백업 레지스터의 `MODE_BIT_UPDATE` 를 남기고 리셋한다. 부트로더는 USB 를 켜기 전에 앱보다 새 슬롯을 내장 플래시로 옮긴다.
> **2026-12-12 바꿈 (B261212R13 · V261212R26)**: 처음에는 QSPI 4 KB 두 칸의 상태 기록(`upd`, NONE/RECEIVING/READY/COPYING)과 새 이미지 · 백업 슬롯으로 만들었다(B261212R8 · V261212R21). 사용자의 예전 프로젝트(stm32h5-w6300) 방식 — 대칭 슬롯 + 슬롯마다 `seq` + rtc 요청 — 으로 바꿨다. 따로 떨어진 기록이 없어지고, 백업 복사가 없어지고, 47 의 되돌리기가 그대로 얹힌다 ([40](40-boot-architecture.md) 4 · 8절).
> 관련: [40](40-boot-architecture.md) 2 · 4 · 5 · 6절 설계 · [43](43-usb-download.md) 예비 경로 · [45](45-recovery.md)

---

## 1. 만든 것

| 곳 | 무엇 |
|---|---|
| `ap/modules/boot/boot.c` (앱에 새로, 부트로더와 슬롯 코드가 같다) | 슬롯 판정 · 고르기: `bootGetSlotInfo` · `bootGetFirmInfo` · `bootGetPendingSlot` · `bootGetNewestSlot` · `bootGetNextSeq` · `bootCalcCrc`. 앱만 `bootGetWriteSlot` · `bootCommitSlot`(메타 → TAG). CLI `boot slot` |
| 부트로더 `boot.c` | `bootUpdateFirm()`(앱보다 새 슬롯) · `bootRestoreFirm()`(앱이 없을 때 가장 새 슬롯) → `bootApplySlot()`: 내장 TAG 지우기 → `bootCopy` → 메타 → TAG → 판정. 앱 영역 판정도 슬롯과 같은 `bootVerifyImage(tag, img)` 하나로 |
| 부트로더 `ap.c` `bootUp()` | `MODE_BIT_UPDATE` 면 `bootUpdateFirm()`. 점프가 실패하면 `bootRestoreFirm()` 뒤 한 번 더 점프 (h5) |
| 앱 `cmd_boot.c` | `FW_BEGIN` 이 슬롯을 고르고, `FW_ERASE` 가 머리 + 크기를 지우고, `FW_WRITE` 는 슬롯 `+0x1000` 부터, `FW_END` 가 `bootCommitSlot`. `RESET` 은 이번 부팅에 받은 슬롯이 있을 때만 `resetToUpdate()` |
| `hw_def.h` (둘 다) | `FLASH_ADDR_SLOT0 0x9001_0000` · `FLASH_ADDR_SLOT1 0x9011_0000` · `FLASH_SIZE_SLOT 1 MB` · `FLASH_SLOT_MAX 2`. rtc 번호 `RESET_MAGIC 2` · `BOOT_MODE 3` · `RESET_BITS 4` · `RESET_CNT 5` |
| 없앤 것 | `hw/driver/upd.c` · `upd.h` · `_USE_HW_UPD` · CLI `upd` · `FLASH_ADDR_UPDATE` · `FLASH_ADDR_BACKUP` · 부트로더 예비 경로의 "남은 상태 지우기" |
| `err_code.h` · `tools/cmdproto.py` | `ERR_BOOT_NO_PENDING 0x0016` (h5 와 같은 값) |
| `tools/download.py` | 글자만 바꿨다 (`RECEIVING` · `READY` · `upd info` → 슬롯 · `boot slot`). 명령 순서는 그대로다 |

## 2. 슬롯

```
슬롯 +0x0000  firm_tag_t   magic "TAG " · fw_addr 0x0801_A000 · fw_size · fw_crc · tag_crc   ← 맨 마지막에 쓴다
     +0x0020  boot_slot_t  magic "SLOT" · seq · flags 0xFFFFFFFF · crc                      ← TAG 바로 앞에 쓴다
     +0x1000  이미지 (0x0801_A000 에 놓일 그대로)
내장 0x0801_8000 TAG 페이지도 같은 자리에 firm_tag_t · boot_slot_t (옮길 때 슬롯에서 복사)
```

- 슬롯이 맞다 = 메타(`magic` · `crc` · `seq != 0`) + TAG(`magic` · `tag_crc` · 범위) + `firm_ver_t`(`firm_size == fw_size`, `firm_addr`) + 이미지 CRC.
- `seq` 비교는 차이로(`(int32_t)(a - b) > 0`), 0 은 "모름" 으로 예약 — 넘침과 깨진 메타를 막는다 ([40](40-boot-architecture.md) 8절 검토 1).
- 업데이트 요청은 받은 직후 `RESET` 에서만 — UF2 로 쓴 앱(seq 0) 위에서 옛 슬롯으로 내려가지 않게 (검토 2).
- 플래시 쓰기 횟수: 한 번 받으면 QSPI 슬롯 머리 지우기 1 · 쓰기 2, 내장 TAG 페이지 지우기 1 · 쓰기 2. 평소 부팅에는 쓰지 않는다.

## 3. 보드에서

### B261212R13 · V261212R26 / R27 (2026-12-12)

| 시험 | 결과 |
|---|---|
| 부트로더 R13 UF2 (`0x0800_8000 ~ 0x0801_4670`) | 앱 R25 로 바로 점프 |
| R25 에서 `download.py --direct` | **부트로더에 머물지 않았다** — R25 는 부팅 요청을 옛 번호(30)에, R13 은 3 번을 본다. 번호를 옮긴 첫 번만의 일. 앱 R26 은 UF2 로 썼다 |
| R26 첫 부팅 | 원인 `POWER` (새 번호에 magic 이 없다, 예상대로). `firm seq 0`, 슬롯 둘 다 none (옛 배치의 데이터는 TAG 가 없어 걸러짐) |
| 주 경로 R26 → R26 (같은 이미지) | 슬롯 0 에 `seq 1`. 부트로더는 `MODE_BIT_UPDATE` 를 받았지만(`boot mode 0x2`) 앱과 같은 이미지라 **옮기지 않았다** (`firm seq 0` 그대로). 설계대로 |
| **주 경로 R26 → R27** | 받을 슬롯 1(빈 슬롯), 지우기 0.34 s, 쓰기 0.78 s (109.7 KB/s), CRC `0x5CF5` = PC → `RESET` → **R27 로 다시 붙음 1.6 s, 합계 3.00 s**. `boot slot`: `firm seq 2` = 슬롯 1, 슬롯 0 의 R26(seq 1)은 되돌릴 이미지로 남음, 다음 받을 슬롯 0 |
| **옮기다 꺼짐 흉내** — 앱 CLI `flash erase 0x08018000 8192` (내장 TAG 만) → `reset reset` | `firm none, pending 1` → 리셋 뒤 **R27 `firm seq 2` 로 살아남** (`bootRestoreFirm` → 슬롯 1) |
| 받지 않고 `RESET` 만 | `boot mode 0x0`, 그냥 리셋 (요청이 남지 않는다) |
| R27 에서 `--direct` (예비 경로) | 앱 → `FW_UPDATE` → 부트로더 R13 에 머묾 1.1 s → 쓰기 0.49 s (175.6 KB/s) → 점프, 합계 1.74 s. 원인 `RESET_BIT_JUMP` · `firm seq 0` |

- 부트로더가 옮기는 시간은 이번에 따로 재지 못했다. 부트로더는 USB 를 열기 전에 옮기고 점프하므로 그 로그가 PC 로 나가지 않는다 (처음 설계 때는 `upd` 에 `apply_ms` 를 남겼다). `RESET` → 다시 붙기 1.6 s 안에 TinyUF2 · 옮기기 · 앱 USB 열거가 다 들었다.
- **찾은 것 — 예비 경로 뒤의 `pending 0`.** 예비 경로로 쓴 앱은 `seq 0` 이라, 슬롯 0 의 옛 R26 이 "앱보다 새것" 으로 보인다(40 8절 검토 2 와 같은 상황). 업데이트 요청은 받은 직후에만 남기므로 R26 으로 내려가지는 않는다. 그런데 지금 앱(R27)과 같은 이미지가 슬롯 1(seq 2)에 있으니, **앱 seq 가 0 이면 같은 이미지가 든 슬롯의 seq 를 앱 seq 로 보면** 이 오해가 없어진다. 47 에서 고른다.
- 옛 번호 28~31 의 값(옛 펌웨어가 남긴 것)은 전원을 끌 때까지 남는다. 아무도 읽지 않는다.

### 처음 설계(`upd` 상태 기록 + 백업 슬롯)에서 잰 것 — B261212R8 · V261212R21

| 시험 | 결과 |
|---|---|
| 부트로더 R8 (UF2, 1200 bps 터치) | `upd info`: slot none, seq 0, `NONE` — 처음이라 기록이 없다 |
| 앱 R19(주 경로를 모름)에서 `download.py` | `FW_BEGIN` 에서 `CMD_NO_CMD` → 예비 경로로 넘어가 R20 을 1.70 s 에 씀 |
| **R20 → R21 주 경로** | 시작 0.00 s, 슬롯 지우기 13 ms, 쓰기 0.74 s (110 KB/s, 조각 최대 9 ms), END 확인 51 ms → `READY` → RESET → R21 로 다시 붙음 1.8 s. **합계 2.66 s** |
| 그 뒤 `upd info` | seq 4, `NONE`, new R21 `0xE2C3`, backup 83504 B `0x8CC1` (R20), last `ok (538 ms)` |
| `upd crc bak` · `upd crc new` | `0x8CC1` · `0xE2C3` — 각각 R20 · R21 과 같다 |
| `upd set copying` → 리셋 (옮기다 꺼짐) | 다시 옮김 254 ms, R21, 백업은 R20 그대로 |
| `upd set ready` → 리셋 (백업하다 꺼짐) | 백업부터 다시 873 ms. 이때 지금 앱인 R21 이 백업으로 들어갔다(`0xE2C3`). 실제 흐름에서 `READY` 일 때 내장 앱은 아직 옛 앱이므로 맞는 동작이다 |

- 주 경로의 쓰기(110 KB/s)는 예비 경로(180 KB/s)보다 느리다. QSPI 페이지(256 B) 쓰기와 RTOS cmd 스레드 때문으로 본다. 잰 것은 아니다. 83 KB 에서 0.3 s 차이라 그냥 두었다.
- 옮기는 시간은 내장 플래시 지우기가 대부분이다(뱅크 1 페이지 11 개). 백업은 QSPI 지우기 · 쓰기와 CRC 확인을 더해 약 300 ms 다.
- 옮기는 동안 LED 는 8 KB 마다 토글한다. 0.25~0.5 s 라 눈으로는 짧게 깜박이는 정도다. 눈으로 확인하지는 않았다.

## 4. 정하지 않고 넘긴 것

- **PC 가 `RESET` 을 보낸다.** 리셋 시점을 PC 가 정하므로 `--no-jump` 로 "받아만 두기" 를 할 수 있다. 받아만 둔 슬롯은 그 뒤 `RESET` 이 아닌 리셋으로는 옮기지 않는다(요청이 없다). 나중에 옮기는 명령은 아직 없다.
- 앱의 `DEV_INFO.flags` `FW_STAGE` 비트(61)는 GUI 프로토콜 쪽이라 아직 없다. `download.py` 는 cmd `FW_BEGIN` 의 응답으로 가른다.
- 앱 안에서 QSPI 를 쓰는 곳(cmd 스레드 · CLI `qspi` · `boot slot`)이 여럿이다. 서로 막는 장치(mutex)는 없다. 업데이트 중에 CLI 로 QSPI 를 만지지 않는다.
- 슬롯 CRC 버퍼(256 B)는 static 하나다. cmd 스레드와 CLI `boot slot` 이 동시에 돌면 섞인다. 업데이트 중에 `boot slot` 을 치지 않는다.
- 처음 설계 때 남은 QSPI `0x00_0000` · `0x00_1000` 의 옛 기록은 지우지 않았다. 아무도 읽지 않는다.

## 확인 필요

- [x] 주 경로 — 같은 이미지는 옮기지 않음(seq 1), 다른 이미지(R27)는 빈 슬롯 1 에 받아 옮김 `firm seq 2`, 앱과 같은 슬롯은 남김
- [x] 옮기다 꺼짐 흉내 — 내장 TAG 만 지우고 리셋 → `bootRestoreFirm()` 이 슬롯 1 로 살림
- [x] `RESET` 만 → 요청 없음
- [ ] 세 번째 주 경로 — 앱과 다른 슬롯 0 을 덮는지
- [ ] 부트로더가 옮기는 시간 (로그가 PC 로 나가지 않는다. 다음 부팅의 앱이 읽게 남길지)
- [ ] 진짜 전원 차단 (USB 를 뽑기) — 옮기기가 0.5 s 라 손으로 맞추기 어렵다
- [ ] 900 KB 가까운 큰 앱의 옮기기 시간 · 옮기는 동안의 LED 를 눈으로
