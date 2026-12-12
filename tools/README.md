# tools

PC 쪽 도구. 표준 라이브러리만 쓰고, 시리얼 포트가 필요한 것만 pyserial 을 쓴다.

| 도구 | 하는 일 | 로드맵 |
|---|---|---|
| `setup_tools.py` | 새 PC 점검 — gcc · cmake · ninja · python 버전 | 12 |
| `mkuf2.py` | bin → UF2 (family `0x00C5C5C5`), 드라이브가 보이면 바로 복사 | 20 |
| `mkfwtag.py` | 앱 TAG 만들기 (CRC-16) | 42 |
| `download.py` | USB CDC 로 부트로더에 앱 보내기 | 43 |

아직 아무것도 없다. 표의 로드맵 단계에서 만든다.
