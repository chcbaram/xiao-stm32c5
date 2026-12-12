# 12. 프로젝트 구조와 빌드

> `firmware/stm32c5-fw`(앱)와 `firmware/stm32c5-boot`(부트로더)의 디렉터리, 계층 규칙, 빌드 타깃. NUCLEO-C5A3ZG `stm32c5-ai` 의 구조를 그대로 따르고, 부트로더와 나누는 방식은 FRDM-IMXRT1186 을 따른다. 앱은 20 에서 이 모양으로 만들었다(`bsp/handoff.c` 가 더해졌다 — [20](20-led-blink-uf2.md)). 부트로더는 41 에서 만들며 고친다.
> 관련: [11-sdk-vendoring.md](11-sdk-vendoring.md) · [40-boot-architecture.md](40-boot-architecture.md)

---

## 1. 디렉터리

```
firmware/
├── docs/
├── stm32c5-fw/                 앱
│   ├── CMakeLists.txt
│   ├── .clang-format
│   ├── .vscode/                c_cpp_properties · tasks (빌드 · UF2 · 다운로드)
│   ├── prj/vscode/             워크스페이스
│   ├── tools/
│   │   └── arm-none-eabi-gcc.cmake   툴체인 (NUCLEO 와 같다)
│   └── src/
│       ├── main.c  main.h      bspInit → hwInit → apInit → apMain
│       ├── ap/                 애플리케이션. 벤더 HAL 금지
│       │   └── modules/        module · cli · cmd · test
│       ├── bsp/                bsp.c (클럭, delay, millis), 점프
│       │   ├── device/         system_stm32c5xx.c · hal_conf · it · syscalls
│       │   ├── startup/        startup_stm32c5a3xx.c
│       │   └── ldscript/       stm32c5-fw.ld
│       ├── hw/                 hw.c (초기화 순서, 배너), hw_def.h (_USE_HW_*)
│       │   └── driver/         led · button · usb(cdc) · flash · reset · fault · rtc …
│       ├── common/             포터블 코드. 벤더 금지
│       │   ├── def.h  err_code.h
│       │   ├── core/           qbuffer · util_core (CRC 포함)
│       │   └── hw/
│       │       ├── include/    드라이버 공개 헤더
│       │       └── src/        cli · swtimer · cmd 패킷 (포터블)
│       └── lib/                ST HAL2 · CMSIS · TinyUSB (11), SOURCES.md
└── stm32c5-boot/               부트로더
    ├── CMakeLists.txt          ../stm32c5-fw/src/{common,hw/driver,lib} 를 경로로 가져온다
    ├── .vscode/  prj/
    ├── tools/
    │   ├── cmdproto.py         cmd 패킷 (43)
    │   └── download.py         USB CDC 다운로드 (43)
    └── src/
        ├── main.c
        ├── ap/                 boot 판정 · cmd 처리
        ├── bsp/                ldscript/stm32c5-boot.ld, 점프
        └── hw/                 hw.c · hw_def.h (부트로더가 켜는 드라이버만)
```

PC 쪽 공용 도구(`mkuf2.py` · `mkfwtag.py` · `setup_tools.py`)는 저장소 맨 위 `tools/` 에 둔다.

## 2. 계층 규칙

NUCLEO 와 같다.

| 계층 | 할 일 | 부를 수 있는 것 |
|---|---|---|
| `ap` | 기능 · 모듈 · CLI 명령 | `hw` 의 공개 헤더 (`common/hw/include`) |
| `hw` | 드라이버. HAL 을 감싼다 | `bsp`, `lib` |
| `bsp` | 클럭 · 시간 · 점프 · 장치 파일 | `lib` |
| `common` | 칩과 무관한 코드 | 아무것도 (표준 C 만) |

`ap` 에서 `stm32c5xx_hal_*.h` 를 include 하지 않는다.

## 3. 빌드 타깃

```bash
cd firmware/stm32c5-fw
cmake -S . -B build -G Ninja
cmake --build build              # stm32c5-fw.elf · .bin · .hex · .map
cmake --build build --target uf2 # build/stm32c5-fw.uf2 (20 ~ 41)
cmake --build build --target flash-uf2   # XIAOC5BOOT 에 복사. 없으면 UF2_WAIT(30)초 기다린다 (20)
cmake --build build --target download    # USB CDC 로 부트로더 · 앱을 거쳐 (43 ~)
```

부트로더도 같은 모양이다. `flash-uf2` 로 설치한다.

### VSCode 태스크

`stm32c5-fw/.vscode/tasks.json` (워크스페이스 `prj/vscode/stm32c5-fw.code-workspace`). 기본 빌드(`Cmd+Shift+B`)는 `build-build`.

| 태스크 | 하는 일 | 언제부터 |
|---|---|---|
| `build-configure` | `cmake -S . -B build -G Ninja` | 20 ✅ |
| `build-build` | 빌드 (기본) | 20 ✅ |
| `build-rebuild` · `build-clean` | 다시 빌드 · 지우기 | 20 ✅ |
| `build-uf2` | `build/stm32c5-fw.uf2` 만 만든다 (손으로 끌어다 복사할 때) | 20 ✅ |
| `down-uf2` | 빌드 → UF2 → `XIAOC5BOOT` 에 복사. 드라이브가 없으면 30 초 기다린다 — 실행하고 리셋을 두 번 누른다 | 20 ✅ |
| `down-cdc` | 빌드 → TAG 붙이기(`mkfwtag.py`) → **USB CDC 로 부트로더를 거쳐** 내장 플래시에 (`download.py`, 예비 경로). 앱이 돌고 있으면 `FW_UPDATE` 로 부트로더로 보낸 뒤 받는다. 리셋 두 번이 필요 없다 | 43 |
| `down-stage` | 빌드 → 앱에 보내 **외부 플래시 슬롯**에 → 리셋 → 부트로더가 검증 · 백업 · 옮기기 (주 경로). 다운로드의 기본이 된다 | 46 |

- 42 에서 앱이 `0x0801_A000` 으로 옮겨 가면 `down-uf2` 는 앱에 쓰지 않는다(TinyUF2 가 `0x0800_8000` 의 부트로더를 덮게 된다). 그때부터 앱의 `down-uf2` 는 지우고 `down-cdc` · `down-stage` 를 쓴다. `down-uf2` 는 부트로더(`stm32c5-boot`) 쪽 태스크로 남아 부트로더 설치 · 복구에 쓴다.
- 포트는 USB 일련번호(칩 UID)와 인터페이스(CDC 1)로 찾는다. 이름을 적지 않는다 ([61](61-device-protocol.md) 2절).

## 4. 부트로더와 앱이 코드를 나누는 방식

- 드라이버 소스는 **앱 쪽 한 곳**에만 둔다. 부트로더는 CMake 에서 파일을 골라 가져오고, 자기 `hw_def.h` 로 무엇을 켤지 정한다.
- 그래서 앱에서 USB CDC · 플래시 드라이버를 고치면 부트로더도 다시 빌드해야 한다. 부트로더는 자주 바꾸지 않으므로 41 이후로는 **부트로더 버전을 배너와 `firm_ver_t` 에 찍어** 어떤 것이 들어 있는지 알 수 있게 한다.

## 확인 필요

- [ ] 부트로더가 TinyUSB 전체를 넣고도 64 KB 안에 들어가는지 — 41
- [ ] `check_layers.py` (FRDM) 를 가져올지 — 20 에서 구조가 서면 정한다
