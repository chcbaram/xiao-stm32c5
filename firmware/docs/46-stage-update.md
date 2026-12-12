# 46. 외부 플래시 업데이트 (주 경로)

> 앱이 돌면서 새 이미지를 **외부 QSPI 플래시 슬롯**에 받는다. 받는 동안 USB 는 끊기지 않는다. 다 받으면 **상태 기록**(QSPI 4 KB × 2 칸에 번갈아)에 `READY` 를 남긴다. 리셋 뒤 부트로더가 USB 를 켜기 전에 지금 앱을 백업 슬롯에 뜨고 새 이미지를 내장 플래시로 옮긴다. 83 KB 앱 기준으로 받기 2.7 s, 백업 + 옮기기 **0.54 s** 다. 옮기다 꺼진 경우(`COPYING`)와 백업하다 꺼진 경우(`READY`)를 상태 기록으로 흉내 냈더니 둘 다 다시 해서 끝냈다(부트로더 B261212R8 · 앱 V261212R21, 2026-12-12).
> 관련: [40](40-boot-architecture.md) 2 · 4 · 5절 설계 · [43](43-usb-download.md) 예비 경로 · [45](45-recovery.md)

---

## 1. 만든 것

| 곳 | 무엇 |
|---|---|
| `hw/driver/upd.c` · `common/hw/include/upd.h` (앱 · 부트로더 같은 파일) | 상태 기록. `updGetState` · `updSetState` · `updCalcCrc`(주소 어디든, `flashRead`). CLI `upd info` · `upd set <state>` · `upd crc new\|bak` |
| `hw_def.h` (둘 다) | `_USE_HW_UPD`, `FLASH_ADDR_UPDATE 0x9001_0000` · `FLASH_ADDR_BACKUP 0x9011_0000` · `FLASH_SIZE_UPDATE 1 MB` (메모리 맵 절대 주소, `flash.c` 가 QSPI 로 넘긴다). 상태 기록 칸 `UPD_QSPI_ADDR_A 0x00_0000` · `_B 0x00_1000` 은 `upd.c` 안 |
| 앱 `cmd_boot.c` | `FW_BEGIN` · `FW_ERASE` · `FW_WRITE` · `FW_END` · `FW_VERIFY` 를 슬롯에. 앱의 cmd 데이터 최대 길이를 264 → 1024 로 늘렸다(부트로더와 같은 1008 B 조각) |
| 부트로더 `boot.c` | `bootIsUpdate()` · `bootUpdateFirm()`(err_code): `ap.c` 의 `bootUp()` 이 1 단계(요청 확인)에서 update 요청을 보고 2 단계에서 옮긴다. 점프(앱 검사) 전. 백업 `bootBackupFirm()`, 옮기기 `bootCopyFirm()` — 둘 다 `bootCopy(dst, src, size)` 하나(`flashRead` → `flashWrite`). TAG 쓰기를 `bootWriteTag()` 로 빼서 cmd `FW_END` 와 같이 쓴다 |
| 부트로더 `cmd_boot.c` | 예비 경로 `FW_BEGIN` 이 남은 상태(`READY` 등)를 `NONE` 으로 지운다. 직접 받은 앱을 다음 부팅에 옛 슬롯으로 덮어쓰지 않게 |
| `tools/download.py` | 앱이 돌면 주 경로로 보낸다. 앱이 `FW_BEGIN` 에 `CMD_NO_CMD` 로 답하면(옛 앱) 예비 경로로. `--direct` 는 예비 경로를 강제한다. `--no-jump` 는 `READY` 까지만 하고 리셋하지 않는다 |

## 2. 상태 기록 (`upd_state_t`)

40 4절의 구조에 `apply_ms`(부트로더가 옮기는 데 걸린 시간)를 더했다. 읽을 때는 `rec_crc` 가 맞는 칸 중 `seq` 가 큰 쪽을 쓴다. 쓸 때는 최신이 아닌 칸을 지우고 `seq + 1` 로 쓴 뒤 다시 읽어 본다.

| 상태 | 남기는 쪽 | 부트로더 |
|---|---|---|
| `RECEIVING` | 앱 `FW_BEGIN` | 무시한다 |
| `READY` | 앱 `FW_END` (슬롯 CRC 를 확인한 뒤) | 슬롯 CRC 재확인 → 백업 → `COPYING` |
| `COPYING` | 부트로더 (백업 뒤) | TAG 지우기 → 앱 지우기 → 옮기기 → TAG → 내장 CRC 확인 → `NONE`, 결과 `ok` |
| `NONE` | 끝 | 평소대로 |

- 결과(`last_result`)는 `ok` · `new image crc error` · `backup error` · `copy error` 중 하나다. 실패해도 상태는 `NONE` 으로 둔다. TAG 가 없으면 부트로더가 머무므로 예비 경로로 살린다.
- 주 경로로 한 번 업데이트하면 기록을 4 번 쓴다(`RECEIVING` → `READY` → `COPYING` → `NONE`). 평소 부팅에는 쓰지 않는다.
- 슬롯 CRC 는 512 B 씩 읽어 계산한다. 83 KB 에 50 ms 걸린다. 버퍼는 static 이다(앱 cmd 스레드 스택이 1.5 KB 라서).
- `VERIFY` · `ROLLBACK` 은 정의만 해 두었다. 부트로더는 아직 이 둘에 아무것도 하지 않는다 (47).

## 3. 보드에서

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

- **PC 가 `RESET` 을 보낸다.** 40 5절에서는 앱이 `FW_END` 뒤 스스로 리셋한다고 적었다. 그런데 PC 가 리셋 시점을 정하면 `--no-jump` 로 "받아만 두고 나중에 적용" 을 할 수 있어서 이렇게 바꿨다.
- 앱의 `DEV_INFO.flags` `FW_STAGE` 비트(61)는 GUI 프로토콜 쪽이라 아직 없다. `download.py` 는 cmd `FW_BEGIN` 의 응답으로 가른다.
- 앱 안에서 QSPI 를 쓰는 곳(cmd 스레드 · CLI `qspi`)이 둘이다. 서로 막는 장치(mutex)는 없다. 업데이트 중에 CLI 로 QSPI 를 만지지 않는다.
- 진짜로 전원을 뽑아서 하는 시험은 하지 않았다. 옮기기가 0.5 s 안에 끝나서 손으로 맞추기 어렵다. 상태 기록을 바꿔서 흉내 냈다.

## 확인 필요

- [x] 주 경로로 받아 부트로더가 옮기는지 — R20 → R21
- [x] `COPYING` · `READY` 에서 끊긴 뒤 다시 하는지 — 상태 기록으로 흉내 냄
- [ ] 진짜 전원 차단 (USB 를 뽑기) — 옮기기가 너무 짧다. 필요하면 부트로더에 시험용 지연을 넣고
- [ ] 슬롯에 틀린 이미지가 있을 때(`new image crc error`) — 코드만 있다
- [ ] 900 KB 가까운 큰 앱의 옮기기 시간
- [ ] 옮기는 동안의 LED 를 눈으로
