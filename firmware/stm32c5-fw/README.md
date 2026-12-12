# stm32c5-fw

펌웨어(앱). 로드맵 20~41 에서는 `0x0800_8000` 에 바로 놓고 UF2 로 기록한다. 로드맵 42 부터는 `0x0801_A000` 으로 옮기고 부트로더 뒤에서 돈다.

```bash
cmake -S . -B build -G Ninja
cmake --build build                     # build/stm32c5-fw.elf · .bin · .hex · .map
cmake --build build --target uf2        # build/stm32c5-fw.uf2
cmake --build build --target flash-uf2  # XIAOC5BOOT 에 복사 (없으면 30 초 기다린다, 그 사이 리셋 두 번)
```

구조는 [../docs/12-project-skeleton.md](../docs/12-project-skeleton.md), 첫 기록은 [../docs/20-led-blink-uf2.md](../docs/20-led-blink-uf2.md).

VSCode: `prj/vscode/stm32c5-fw.code-workspace` 를 연다. `Cmd+Shift+B` 빌드, 태스크 `down-uf2` 로 기록. 부트로더가 생기면 `down-cdc`(43) · `down-stage`(46)로 기록한다 ([../docs/12-project-skeleton.md](../docs/12-project-skeleton.md) 3절).
