# baram-xiao-c5

XIAO STM32C5 시험용 GUI (Rust · eframe/egui). 겉모습과 구조는 baram-can-studio 와 같다.

- 보드의 USB CDC 1 (`XIAO-C5 DATA`) 에 붙어 로그 · 장치 정보 · 모듈 목록 · 스트림 · 파라미터를 다룬다.
- CDC 0 (`XIAO-C5 CLI`) 은 GUI 안의 VT100 터미널로 쓴다. 별도 시리얼 터미널이 필요 없다.
- IMU(LSM6DS3TR-C) 데이터를 그래프와 3D 자세 상자로 본다.
- 확장 핀에 기능(모듈)을 더하면, 보드가 알려 주는 설명만으로 범용 패널 · 파라미터 칸이 생긴다. 더 좋은 화면이 필요하면 `ModulePanel` 하나를 더한다.

아직 코드가 없다. 로드맵 62 에서 채운다. 설계는 [../../firmware/docs/60-gui-architecture.md](../../firmware/docs/60-gui-architecture.md), 규격은 [61-device-protocol.md](../../firmware/docs/61-device-protocol.md).
