# stm32c5-boot

우리 부트로더. TinyUF2 가 `0x0800_8000` 으로 점프하면 여기서 시작한다. 앱을 검사해서 넘어가거나, 머물러서 USB CDC 로 새 앱을 받는다.

아직 코드가 없다. 로드맵 41 에서 채운다. 설계는 [../docs/40-boot-architecture.md](../docs/40-boot-architecture.md) 에 있다.
