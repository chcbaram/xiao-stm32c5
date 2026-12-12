# 69. GUI CLI 터미널

> 보드 CDC 0 (`XIAO-C5 CLI`) 을 GUI 안에서 VT100 터미널로 쓴다. 별도 시리얼 터미널(baram-term)이 없어도 된다. 실제 보드(V261213R32)에서 `imu info` · `help` 를 쳐서 확인했다 (2026-12-13).
> 관련: [60](60-gui-architecture.md) 7절 설계 · [62](62-gui-skeleton.md) 뼈대 · [22](22-usb-cli-log.md) CDC 두 채널

---

## 1. 만든 것

| 층 | 파일 | 내용 |
|---|---|---|
| 해석기 + 화면 모델 | `crates/core/src/term/mod.rs` | [`vte`](https://crates.io/crates/vte) 0.15 (`default-features = false`, no_std) 로 바이트를 사건으로, 글자 격자 · 커서 · 삽입 모드 · 스크롤백(10,000 줄)은 우리 코드. 시험 12 |
| 키 | `crates/core/src/term/keys.rs` | 키 → 바이트 (60 7절 표), Ctrl + 글자, 붙여넣기 줄 끝 → CR, **한글 → 두벌식 영문 키** (자모 · 음절 모두). 시험 2 |
| 포트 | `crates/app/src/backend/mod.rs` `CliLink` | DATA 에 붙은 뒤 CLI 포트를 연다. 받기 스레드 → `Event::Cli`, 화면은 `Event::CliOpened` 로 받은 `Sender` 로 **작업 스레드를 거치지 않고** 보낸다. 보내기 스레드는 64 B 씩 2 ms 간격 (붙여넣기) |
| 위젯 | `crates/app/src/panels/terminal.rs` | 보이는 줄만 그린다, 커서, 마우스 선택 · 복사, 휠 · PgUp/PgDn 스크롤, 강조, `── reconnected ──` |
| 화면 | `app.rs` | 아래 패널을 **TERMINAL · LOG 탭**으로 (`theme::section_tabs`). DEVICE · 상태 줄에 CLI `OPEN` · `BUSY` |
| 가상 장치 | `backend/virtual_dev.rs` | 가짜 CLI — 펌웨어 `cliUpdate` 와 같은 바이트(에코 · `\b \b ESC[1P` · `ESC[4h c ESC[4l` · 이력 `ESC[nD ESC[nP`). 명령 `help` · `info` · `imu info` · `led` · `color` · `clear` |
| 캡처 | `dev.rs` | `_TAB` (terminal · log), `_TYPE` (CLI 가 열리면 칠 글자, `;` = Enter) |

지원하는 VT100 (60 7절 "처음"): CR · LF(줄 처음으로도) · BS · TAB · BEL(상태 줄 `BEL`), `ESC[nA/B/C/D/G/d/H/f`, `ESC[nJ` · `ESC[nK` · `ESC[nP` · `ESC[n@` · `ESC[nX`, `ESC[4h/l`, `ESC[?25h/l`, `ESC[...m` (굵게 · 밑줄 · 반전 · 16 · 256 · RGB), `ESC 7/8` · `ESC[s/u`. 모르는 코드는 찍지 않고 센다 (상태 줄 CLI 툴팁 `VT unknown`).

## 2. 왜 이렇게

- **화면 모델은 "스크롤백 끝의 rows 줄"** 이다. 커서는 그 안에서만 위로 간다. 펌웨어 CLI 는 줄 단위라 전체 화면 터미널의 고정 격자보다 단순하고, 강조 · 선택을 줄 단위로 붙이기 쉽다. 줄은 들쭉날쭉(쓴 만큼만 칸)이고, 폭을 넘으면 다음 줄로 넘긴다. 이미 쓴 줄은 창 크기가 바뀌어도 다시 접지 않는다.
- `ESC[2J` 는 화면 줄을 그 자리에서 비운다 (스크롤백으로 밀지 않는다, xterm 과 같다).
- **키는 화면이 바로 보낸다.** 작업 스레드는 연결 중 응답을 최대 2 초 기다릴 수 있어서, 거기를 거치면 타자가 밀린다.
- **CLI 포트를 못 열어도 DATA 는 그대로 쓴다.** serialport 는 배타로 열어서 baram-term 이 쥐고 있으면 실패한다 → `BUSY` 와 안내 글.
- **한글 입력**: 터미널은 IME 를 켜 달라고 하지 않는다 (TextEdit 가 아니다). 그래도 한글 자모 · 음절이 들어오면 두벌식 자판의 영문 키로 되돌린다 (`ㅗㄷㅣㅔ` → `help`, `닭` → `ekfr`).
- 로그(CDC 1)와 터미널(CDC 0)은 섞지 않고 탭으로 나눈다. 60 3절의 "아래 터미널 + 맨 아래 접은 로그" 대신 탭 하나로 — 높이가 모자라서다.

## 3. 확인 (2026-12-13)

| 항목 | 결과 |
|---|---|
| `cargo test --workspace` | proto 10 · core 17 (term 12 · keys 2 · log 3) · app 4 통과 |
| clippy `-D warnings` · no_std (`thumbv8m.main-none-eabihf`) | 통과 |
| 가상 장치 | `help` · `info` · `color` · `imu ifo` — 프롬프트 색, `[OK]` · `[W_]` · `[E_]` 강조, 16 색, 굵게 · 밑줄 · 반전, 커서 |
| 실제 보드 V261213R32 | baram-term 을 닫고 연결 → CLI `/dev/cu.usbmodem141101 OPEN`. `imu info` · `help` 출력과 다음 프롬프트 |
| 포트를 다른 프로그램이 쥠 | pyserial `exclusive=True` 로 CLI 포트를 쥐고 연결 → CLI `BUSY` + 안내, DATA 는 ONLINE |
| 화면 | Dark(실제 보드) · Light(가상) 캡처를 눈으로 봄 |

![실제 보드, 터미널](../../software/baram-xiao-c5/docs/images/69-board-terminal-dark.png)

## 4. 막혔던 것

- 처음 쓴 시험 하나가 틀렸다: `ESC[A` 는 칸을 그대로 둔다 → 기대값을 고침.
- 펌웨어 `cli_gui.c` (60 확인 필요) 는 지금 부르는 곳이 없다. 스크롤 영역 · 선 문자(G0/G1)를 쓰는데, 쓰는 명령이 생기면 60 7절 "나중" 줄을 넣는다.

## 확인 필요

캡처는 키를 치지 못한다 (`_TYPE` 은 바이트를 바로 보낸다). 아래는 손으로 확인해야 한다:

- [ ] 키보드: 화살표 · Home · End · Backspace · Delete · Tab · Ctrl-C 가 보드 줄 편집과 맞는지, 이력(↑↓)
- [ ] macOS 한글 입력 상태에서 실제로 무엇이 들어오는지 (자모 낱자 · 조합 음절 · IME 사건) — 변환 함수는 시험으로만 봤다
- [ ] 마우스 선택 · `Cmd+C` · `Cmd+V` (붙여넣기 나눠 보내기)
- [ ] 보드 리셋 뒤 `── reconnected ──` 와 다시 열기 — 코드는 있고 재지 않았다
- [ ] Windows · Linux 의 Ctrl+C (Copy 사건으로 옴 → 선택이 없으면 0x03 을 보낸다)
- [ ] 한글 같은 넓은 글자는 한 칸으로 셈 — 펌웨어 출력은 ASCII 라 지금은 문제없다
