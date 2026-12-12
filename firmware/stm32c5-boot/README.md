# stm32c5-boot

우리 부트로더. TinyUF2 가 `0x0800_8000` 으로 점프하면 여기서 시작한다. 앱을 검사해서 넘어가거나, 머물러서 USB CDC 로 새 앱을 받는다.

지금(41)은 골격이다. RTOS 없이 한 루프로 LED(200 ms) · USB CDC × 2(CLI · 로그) · CLI · reset · 내장 플래시 · QSPI 를 돌리고, 앱으로는 아직 넘어가지 않는다. 앱과 독립된 프로젝트다 — 드라이버 · bsp · common · lib 를 `src/` 에 복사해 가진다(앱에서 가져온 사본). 일은 모듈 `update` 로 돈다(usb · log · cli).

```bash
cmake -S . -B build -G Ninja
cmake --build build --target flash-uf2   # 리셋 두 번 → XIAOC5BOOT 에 복사
```

기록: [../docs/41-boot-skeleton.md](../docs/41-boot-skeleton.md). 설계: [../docs/40-boot-architecture.md](../docs/40-boot-architecture.md).
