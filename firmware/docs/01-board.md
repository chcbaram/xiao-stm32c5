# 01. 보드 — 회로도에서 읽은 것

> XIAO STM32C5 회로도 v1.0(2026-06-01)과 Seeed 위키에서 확인한 핀 · 버튼 · 전원 · 부품. 펌웨어가 의존하는 사실만 적는다.
> 관련: [02-memory-map.md](02-memory-map.md) · [03-boot-chain.md](03-boot-chain.md)
>
> 출처: `hardware/Seeed-Studio-XIAO-STM32C5-v1.0.pdf` (블록도 3쪽, 전원 4쪽, MCU · 헤더 5쪽, 버튼 · IMU · 플래시 6쪽), https://wiki.seeedstudio.com/xiao_stm32c5_getting_started/

![XIAO STM32C5 내부 블록도 — 전원 경로와 MCU 에 붙은 장치 · 핀](images/board-block.svg)

회로도 3쪽 블록도에 4~6쪽의 핀 번호를 얹어 다시 그렸다. MCU 를 가운데 두고 왼쪽에 USB · 전원 쪽 장치 · 버튼 · 클럭, 오른쪽에 버스 장치 · LED · 핀을 둔다. 각 장치의 MCU 핀은 MCU 상자 안 같은 줄에 적었다. 전원 경로는 아래에 있다. 핀의 자세한 내용은 2절 표가 기준이다.

---

## 1. 한눈에

| 항목 | 내용 | 출처 |
|---|---|---|
| MCU | STM32C5A3CGU6, UFQFPN48. Cortex-M33 최대 144 MHz, FPU · DSP | 회로도 3 · 5쪽 |
| 내장 메모리 | 플래시 1 MB, SRAM 256 KB | 위키 |
| USB | USB-C → MCU USB FS (PA11 DN · PA12 DP), 27 Ω 직렬 + ESD. **USB-시리얼 칩 · 디버거 칩 없음** | 회로도 4쪽 |
| 크리스털 | HSE **48 MHz** (PH0/PH1), LSE **32.768 kHz** (PC14/PC15) | 회로도 3 · 5쪽 |
| 외부 플래시 | PY25Q128HA 16 MB, **XSPI1** (QSPI) | 회로도 6쪽 |
| IMU | LSM6DS3TR-C, **I2C2**, 주소 `0x6A` | 회로도 6쪽 |
| CAN | FDCAN2 → TCAN3403 트랜시버 (보드 위). FDCAN1 은 핀만 나온다 | 회로도 4 · 5쪽 |
| 전원 | USB 5 V 또는 배터리 3.7 V. 3.3 V DC-DC 는 TPS628438 (**최대 600 mA**) | 회로도 4쪽 |

## 2. 핀맵

### XIAO 핀 (가장자리)

| XIAO | MCU 핀 | 기본 용도 | 비고 |
|---|---|---|---|
| D0 / A0 | PA0 | ADC | |
| D1 / A1 | PA1 | ADC | |
| D2 / A2 | PA2 | ADC | ROM 부트로더 USART2 TX 와 같은 핀 (AN2606) |
| D3 / A3 | PA3 | ADC | ROM 부트로더 USART2 RX 와 같은 핀 |
| D4 | PB7 | I2C1_SDA | |
| D5 | PB6 | I2C1_SCL | |
| D6 | PA9 | USART1_TX | ROM 부트로더 USART1 TX 와 같은 핀 |
| D7 | PA10 | USART1_RX | ROM 부트로더 USART1 RX 와 같은 핀 |
| D8 | PE2 | SPI_SCK | |
| D9 | PB0 | SPI_MISO | |
| D10 | PB15 | SPI_MOSI | |

### 뒷면 · 추가 패드

| 신호 | MCU 핀 | 내용 |
|---|---|---|
| D11 / D12 | PB8 / PB9 | FDCAN1 RX / TX (트랜시버 없음) |
| D13 / D14 | PB5 / PB13 | FDCAN2 RX / TX → TCAN3403 (AF9). 0 Ω(R45 · R46) 경유 |
| D15 | PB14 | CAN_STB — TCAN3403 대기 모드. **High = 대기** (32 에서 확인: High 면 BIT0 오류). gpio `CAN_STB`, 기본 Low (동작) |
| CAN_H / CAN_L | — | TCAN3403 버스. 120 Ω 종단(JP1)이 기본으로 붙어 있다. 끊으려면 JP1 을 자른다 |
| BAT+ / BAT- | — | 3.7 V 리튬 배터리 |
| TP1 · TP11 | PA14 · PA13 | **SWCLK · SWDIO** (테스트 패드) |
| TP12 · TP13 | NRST · PH2-BOOT0 | 리셋 · BOOT |
| TP4 · TP14 | PA12 · PA11 | USB D+ · D- |
| TP3 · TP2 | — | 3V3 · GND |

SWD 는 테스트 패드뿐이다. 디버거를 쓰려면 TP1 · TP11 · TP2(GND)에 선을 납땜하거나 XIAO Debug Mate 를 쓴다. 이 저장소는 디버거 없이 간다 ([10](10-dev-environment.md)).

### 보드 안에서 쓰는 핀

| 기능 | MCU 핀 | 내용 |
|---|---|---|
| USER_LED (녹색) | **PB12** | **Low 에서 켜진다** (active-low) |
| CHARGE_LED (빨강) | — | 충전 IC 가 직접 켠다. MCU 와 무관 |
| BOOT 버튼 (K2) | **PH2-BOOT0** | 3 절 |
| 리셋 버튼 (K1) | NRST | 3 절 |
| QSPI CS / CLK | PB10 / PB2 | XSPI1_CS · XSPI1_CLK |
| QSPI IO0 · IO1 · IO2 · IO3 | PB1 · PA5 · PA7 · PA6 | XSPI1_IO0~3. 플래시 쪽 WP# · HOLD# 는 100 kΩ 풀업 |
| IMU SDA / SCL | PB4 / PB3 | I2C2. 4.7 kΩ 풀업 |
| IMU INT1 | PC13 | |
| IMU 히터 | PA8 | PWM → MOSFET → 430 Ω × 10 (약 0.58 W, VSYS 에서) |
| BAT_EN | PA15 | 배터리 측정 로드 스위치(TPS22916) 켜기. 100 kΩ 풀다운 |
| BAT_READ | PA4 | ADC. 10 k / 10 k 분압 → **VBAT / 2** |

## 3. 버튼

회로도 6쪽 KEY.

| 버튼 | 연결 | 평소 | 누르면 |
|---|---|---|---|
| K1 리셋 | NRST ← 100 kΩ 풀업 · 100 nF | High | Low → 리셋 |
| K2 BOOT | 3V3 → K2 → 1 kΩ → **PH2-BOOT0**, 100 kΩ 풀다운 · 100 nF | **Low (0)** | **High (1)** |

- **BOOT 버튼은 누르면 High 다.** 리셋 때 BOOT0 = 1 이면 ROM 부트로더로 간다(AN2606 Pattern19, [03](03-boot-chain.md) 4절). 평소에는 0 이라 플래시(TinyUF2)로 부팅한다.
- 부팅한 뒤에는 PH2 를 GPIO 입력으로 읽어 **사용자 버튼**으로 쓴다(로드맵 23). 상품 페이지의 "User button" 은 따로 없다. 회로도의 버튼은 K1 · K2 둘뿐이다.
- Seeed Zephyr DTS 주석에는 BOOT 버튼이 "active-low, 풀업" 이라고 적혀 있다. 회로도와 반대다. **회로도가 맞다** — 23 에서 읽어 누르면 High 임을 확인했다.

## 4. 전원

| 부품 | 역할 |
|---|---|
| TPS22916 (U6) | VBUS 로드 스위치 |
| TPS2116 (U8) | 전원 멀티플렉서. VBUS 가 4.33 V 이상이면 VBUS, 아니면 VBAT → VSYS |
| TPS628438 (U1) | VSYS → 3.3 V DC-DC, **출력 600 mA 까지** |
| SGM40567 | 리튬 배터리 충전 (4.2 V). CHARGE_LED 를 직접 켠다 |

3.3 V 를 쓰는 것은 MCU · QSPI 플래시 · IMU · CAN 트랜시버다. 히터는 VSYS 에서 바로 먹는다.

## 5. 클럭 원천

| 원천 | 값 | 쓸 곳 |
|---|---|---|
| HSIS (내부) | 144 MHz | 시스템 클럭. NUCLEO-C5A3ZG 가 이 방식이다 (PLL 없이 144 MHz) |
| HSE | 48 MHz 크리스털 | USB 48 MHz 원천 후보 (로드맵 21) |
| LSE | 32.768 kHz | RTC |

## 확인 필요

- [x] BOOT 버튼(PH2)이 정말 누르면 High 인지 — **High 다** (23, `button event`, 2026-12-12). 회로도가 맞고 Zephyr DTS 주석이 틀렸다
- [ ] TP 패드가 보드 앞면인지 뒷면인지 — 디버거를 붙일 때만 필요하다
- [x] USB 48 MHz 를 HSE 에서 바로 받을 수 있는지 — 된다. C5 의 CK48 원천은 PSIDIV3 · HSIDIV3 · HSE (HAL `hal_rcc_ck48_clk_src_t`). HSE 발진 확인 (21). USB 로 실제 동작은 22
- [ ] 7 핀 헤더 두 개는 D0~D6 · D7~D10 + 전원 줄로 보인다(U10 `XIAO-Add-On-PRO`). 납땜 전이라 확인하지 않았다
