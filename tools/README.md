# tools

PC 쪽 도구. 표준 라이브러리만 쓰고, 시리얼 포트가 필요한 것만 pyserial 을 쓴다.

| 도구 | 하는 일 | 로드맵 |
|---|---|---|
| `setup_tools.py` | 새 PC 점검 — gcc · cmake · ninja · python 버전 | 12 |
| `mkuf2.py` | bin → UF2 (family `0x00C5C5C5`), `--deploy` 로 드라이브에 복사 — 드라이브가 없으면 1200 bps 터치(44, pyserial). TinyUF2 영역에 걸치면 거부 | 20 ✅ · 44 ✅ |
| `mkfwtag.py` | 앱 bin 앞에 TAG 페이지(8 KB, CRC-16)를 붙여 `-tag.bin` — `0x0801_8000` 부터 쓴다 | 42 ✅ |
| `cmdproto.py` | cmd 패킷(`02 FD`) 클라이언트 — 부트 명령, CRC-16, LOG 패킷 건너뛰기 | 43 ✅ |
| `download.py` | USB CDC 1 로 앱 보내기. 앱이 돌면 **주 경로**(앱이 외부 플래시 슬롯에 받고 리셋 뒤 부트로더가 옮긴다, 46), 옛 앱 · 앱 없음 · `--direct` 면 부트로더 예비 경로(43). `--info` · `-v` · `--no-jump` | 43 ✅ · 46 ✅ |
| `format_diff.py` | 바뀐 줄이 든 묶음(빈 줄 사이)에만 clang-format. `--check` 는 차이만 보이고 종료 코드 1, `--base REV`. 제조사 파일 · `hw_def.h` 는 건너뛴다 ([13](../firmware/docs/13-coding-rules.md) 8절) | 13 ✅ |

나머지는 표의 로드맵 단계에서 만든다. Python 3.9 에서 돌게 쓴다 (macOS 시스템 Python).
