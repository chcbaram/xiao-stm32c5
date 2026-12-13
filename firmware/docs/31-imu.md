# 31. IMU (LSM6DS3TR-C) · I2C

> I2C2 에 붙은 LSM6DS3TR-C 를 HAL2 I2C 폴링으로 읽는다. 가속도 · 자이로 · 온도의 **raw 값과 배율만** 낸다. 자세는 PC 에서 계산한다 ([64](64-imu-attitude.md) 7절). INT1(PC13)의 데이터 준비 펄스로 ODR 을 잰다. 104 · 833 · 1660 · 6660 Hz 에서 ±0.4 % 안이다(V261213R30, 2026-12-13).
> 관련: [01](01-board.md) 2절 핀 · [61](61-device-protocol.md) 9절 모듈 `IMU` · [64](64-imu-attitude.md)

---

## 1. 연결과 설정

| 신호 | 핀 | 설정 |
|---|---|---|
| I2C2 SCL | PB3 | AF9, 오픈 드레인, 보드 풀업 4.7 kΩ |
| I2C2 SDA | PB4 | AF9, 오픈 드레인, 보드 풀업 4.7 kΩ |
| IMU INT1 | PC13 | 입력 풀다운, EXTI13 상승 에지 |
| 주소 | `0x6A` | SA0 = GND, WHO_AM_I `0x6A` |

- AF 번호는 Arduino STM32 코어의 C5A3CG 핀 표에서 찾았다. PB3 은 AF4 면 SDA, AF9 면 SCL 이고, PB4 는 AF9 가 SDA 다.
- I2C 커널 클럭은 리셋 기본값 PCLK1(144 MHz)이다. **TIMINGR 은 손으로 계산하지 않고 ST 의 `stm32_utils_i2c`** 로 구한다(`STM32_UTILS_I2C_ComputeTimingBasic`). 400 kHz 에서 `0x20B42D44` 가 나온다. 이 파일은 NUCLEO `stm32c5-cube` 의 HAL 패키지(같은 판)에서 `src/lib/ST/stm32c5xx_drivers/utils/i2c_timing/` 으로 복사했다 ([SOURCES.md](../stm32c5-fw/src/lib/SOURCES.md)).
- `stm32c5xx_hal_conf.h` 에서 `USE_HAL_I2C_MODULE` 을 켰다. 클럭은 HAL 이 켜지 않으므로(`CLK_ENABLE_NO`) 드라이버가 켠다.

칩 기본값 (`lsm6ds3tr.c` 의 `ODR_DEF` · `ACC_FS_DEF` · `GYRO_FS_DEF`, CLI 로 바꿀 수 있다). 기본값은 `lsm6ds3tr_regs.h` 의 레지스터 값 enum(`LSM6DS3TR_ODR_833Hz` 처럼 ST 헤더 이름)으로 고른다. 칩에 없는 값은 이름이 없어 고를 수 없고, 가속도 범위처럼 순서가 뒤섞인 코드(2 g=0, 16 g=1, 4 g=2, 8 g=3)를 외울 필요가 없다. 자이로는 ST 처럼 `FS_G[3:2]` 와 `FS_125[1]` 을 3비트 값 하나로 묶었다(250=0, 125=1, 500=2, 1000=4, 2000=6).

| 항목 | 기본 | 고를 수 있는 값 |
|---|---|---|
| ODR (가속도 · 자이로 같게) | 833 Hz | 12 · 26 · 52 · 104 · 208 · 416 · 833 · 1660 · 3330 · 6660 |
| 가속도 범위 | ±4 g (0.122 mg/LSB) | 2 · 4 · 8 · 16 |
| 자이로 범위 | ±2000 dps (70 mdps/LSB) | 125 · 250 · 500 · 1000 · 2000 |
| CTRL3_C | BDU · IF_INC | 상 · 하위 바이트가 다른 표본에서 섞이지 않게, 14 B 연속 읽기 |
| INT1 | 가속도 데이터 준비, **펄스 모드**(75 µs) | 래치 모드는 읽기를 놓치면 다음 에지가 오지 않는다 |

- **기본값과 받을 수 있는 값은 칩이 정한다** (사용자 결정, 2026-12-13). ODR · 범위의 단위(Hz · g · dps)는 어느 칩이나 같지만 값은 다르다 — ST 833 · 1660 Hz, TDK 800 · 1600 Hz. 일반 `imu.c` 가 칩에 딸린 숫자를 알면 칩을 바꿀 때 같이 고쳐야 한다. 그래서 처음에 `hw_def.h` 에 둔 `HW_IMU_*` 를 지우고 칩 파일로 옮겼다. `imu.c` 는 `getConfig` 로 묻기만 한다(lcd 가 `getWidth()` 로 묻는 것과 같다). ODR 은 요청 이상인 가장 가까운 값으로 올려 맞추고(`imu odr 800` → 833 Hz, 6660 을 넘으면 Fail), 범위는 정확히 맞아야 한다(`imu acc 3` → Fail). Zephyr · Linux 와 같은 규칙이다(7절). 레지스터 쓰기가 성공한 뒤에만 칩이 지금 값으로 기억한다 — 실패한 설정을 `getConfig` 가 돌려주지 않게.
- **칩 고유 설정(LPF · 고성능 모드 · 펄스 모드 …)은 일반 API 로 내지 않고 칩 기본값을 쓴다.** 대신 **CLI 로는 거의 모든 설정을 바꿔 시험할 수 있게** 칩 드라이버에 자기 명령 `lsm6ds3tr` 를 두었다 (사용자 요청, 2026-12-13 — apm32e103-kit 의 `icm42670` 명령과 같다). 설정 이름은 ST `lsm6ds3tr-c_reg.h` 의 필드 이름 그대로이고, 비트 위치도 그 헤더(Zephyr `hal_st`)로 확인했다. ODR · 범위를 쓸 때는 읽고-고치고-쓰기로 다른 비트(`bw0_xl` 등)를 남긴다.

## 2. 드라이버

예전 프로젝트 두 곳을 따랐다. i2c 는 stm32h5-bd, IMU 는 apm32e103-kit 의 lcd 와 같은 모양이다.

| 파일 | 하는 일 |
|---|---|
| `hw/driver/i2c.c` · `common/hw/include/i2c.h` | stm32h5-bd `i2c.c` 와 같은 API (`i2cBegin` · `i2cReadBytes` · `i2cWriteBytes` · `i2cRecovery`). 채널 표 하나(`I2C2 IMU`), 채널마다 뮤텍스, 실패 횟수. 시작할 때 SCL 9 번 + STOP 으로 버스를 푼다 |
| `hw/driver/imu.c` · `common/hw/include/imu.h` | 일반 IMU. `imu_driver_t`(함수 포인터)를 거쳐서만 칩을 부르고 칩 이름을 모른다. `imuRead` · `imuSetOdr` · `imuSetAccRange` · `imuSetGyroRange` · `imuGetConfig` · `imuGetIntCount`. 칩 드라이버가 건네는 데이터 준비 콜백에서 수를 센다. CLI `imu` |
| `hw/driver/imu/lsm6ds3tr.c` · `common/hw/include/imu/lsm6ds3tr.h` | 칩. 공개는 `lsm6ds3trInit` · `lsm6ds3trInitDriver` 뿐이고 나머지는 static 이다. **INT1(PC13) EXTI 와 `EXTI13_IRQHandler`, 칩 설정 CLI `lsm6ds3tr` 도 여기**에 있다. `_USE_HW_LSM6DS3TR` 로 켠다 |
| `common/hw/include/imu/lsm6ds3tr_regs.h` | 레지스터 번호 · 비트 (FIFO 는 64-3) |

- **lcd 와 같은 모양** (사용자 요청, 2026-12-13): apm32e103-kit 은 `lcd.c` 가 `lcd_driver_t` 를 갖고, 칩 파일 `lcd/ssd1306.c` 의 `ssd1306InitDriver(&lcd)` 가 함수를 채운다. 헤더는 `common/hw/include/lcd.h` 와 `common/hw/include/lcd/ssd1306.h` · `ssd1306_regs.h` 에 둔다. IMU 도 그대로 했다. 다른 칩(ICM42670 등)을 붙일 때는 `imu/xxx.c` 와 `xxxInitDriver` 를 더하고 `imuInit` 에 한 줄을 더한다.
- `imu_raw_t` 는 원시 정수 + 읽은 시각(µs)이다. 설정과 배율(`odr_hz` · `acc_fs` · `gyro_fs` · `acc_scale` · `gyro_scale` · `temp_scale` · `temp_offset`)은 칩의 `getConfig(imu_config_t *)` 하나로 한 번에 받는다 — 낱개 getter 를 두지 않는다 (사용자 제안, 2026-12-13). `imu.c` 는 `init` 뒤와 설정을 바꾼 뒤에 다시 받는다. 61 의 스트림이 "원시 값 × scale" 이라 그대로 맞는다.
- **인터럽트는 칩 드라이버가 받는다** (사용자 요청, 2026-12-13). 어느 핀인지, 펄스 모드인지는 칩 · 보드에 딸린 것이라서다. 칩 드라이버가 EXTI 를 받아 `imu_driver_t.setCallBack` 으로 건 함수를 부른다 — lcd 의 `setCallBack` 과 같다. `imu.c` 는 지금은 수만 센다. 64 의 스트림이 이 콜백으로 읽기를 깨운다. 우선순위는 6 이다(FreeRTOS `MAX_SYSCALL` 5 보다 낮아 콜백에서 세마포어를 줄 수 있다).
- 초기화: `hwInit` 의 `buttonInit` 다음에 `i2cInit` → `imuInit`. `imuInit` 이 칩 드라이버를 꽂고, 칩의 `init` 이 i2c 가 열려 있지 않으면 400 kHz 로 연다. 칩이 없으면 `[E_] imuInit()` 을 남기고 CLI 는 그대로 둔다.

CLI:

| 명령 | 하는 일 |
|---|---|
| `i2c info` | 채널 · 속도 · TIMINGR · 커널 클럭 · 실패 횟수 |
| `i2c scan 1` | 0x08 ~ 0x77 응답 장치 |
| `i2c begin 1 400` · `i2c recovery 1` | 다시 열기 · 버스 풀고 다시 열기 |
| `i2c read 1 dev reg len` · `i2c write 1 dev reg data` | 레지스터 읽기 · 쓰기 (읽기마다 걸린 µs) |
| `imu info` | 칩 · id · ODR · 범위 · 배율 · 데이터 준비 수(`drdy`) · i2c 실패 |
| `imu read` | 표본 하나: raw 와 mg · mdps · °C |
| `imu show` | 0.1 초마다 `imu read` 의 둘째 줄 (키를 누르면 멈춘다) |
| `imu noise [n]` | 정지 상태 노이즈: 데이터 준비마다 n 개(기본 1000), 축마다 평균 · 표준편차 · 최소 · 최대와 µg · mdps · m°C |
| `imu dump n` | 원시 표본 n 개(≤ 2048)를 힙에 모은 뒤 CSV(µs · acc · gyro · temp)로 — PC 에서 FFT. 모으는 동안 출력하지 않아 표본을 놓치지 않는다. 3330 Hz 이상은 읽기가 못 따라가 둘에 하나만 받는다(1663 Hz) |
| `imu fifo [n]` | 칩 FIFO 켜기 (n 표본마다 INT1, 0 = 끔). 인자 없으면 1 초 동안 읽어 표본 수 · 첫 표본 — 스트림은 끈 채로 ([64-imu-fifo](64-imu-fifo.md)) |
| `heater info` · `heater on\|off` · `heater float` | 히터 PA8 켜고 끄기, `float` 는 리셋 상태(아날로그)로 — 노이즈 비교 시험용 |
| `imu rate` | 1 초 동안 데이터 준비 수(= 실제 ODR), 14 B 읽기 100 번 평균 시간 |
| `imu odr N` · `imu acc N` · `imu gyro N` | 일반 설정 바꾸기. ODR 은 맞춘 값을 보인다(`odr 800 : OK, set 833 Hz`) |
| `lsm6ds3tr info` | 칩 고유 설정 13 개의 지금 값 · 레지스터[비트] · 설명 |
| `lsm6ds3tr set 이름 값` | `drdy_pulsed` · `bw0_xl` · `lpf1_bw_sel` · `bdu` · `lpf1_sel_g` · `drdy_mask` · `ftype` · `xl_hm_mode` · `hpm_g` · `hp_en_g` · `g_hm_mode` · `hpcf_xl` · `lpf2_xl_en`. 범위 밖이면 거부 |
| `lsm6ds3tr read reg len` · `lsm6ds3tr write reg data` | 레지스터 직접 (표에 없는 것) |

## 3. 잰 값 (V261213R30)

| 항목 | 값 |
|---|---|
| `i2c scan 1` | `0x6A` 하나 |
| INT1 / ODR | 104 → **104 Hz**, 833 → **832 · 831 Hz**, 1660 → **1663 Hz**, 6660 → **6651 Hz** |
| 14 B 읽기 (400 kHz) | **426 µs** 평균, 실패 0 / 100. 이론 값(17 B × 9 비트 / 400 kHz = 383 µs)에 시작 · 정지 몫 |
| 가속도 (보드 정지) | 85 · −974 · 275 mg → 크기 **1.01 g** |
| 자이로 (보드 정지, 833 Hz) | **표본마다 ±360 LSB(±25 dps)까지 흔들린다** (15 번). 데이터시트 노이즈(5 mdps/√Hz → 약 0.1 dps)의 100 배쯤 |
| 자이로 (보드 정지, 104 Hz) | ±10 ~ 25 LSB (약 1 dps) — ODR 을 낮추면 준다. 그래도 데이터시트의 10 배쯤 |
| 가속도 노이즈 | ±17 LSB(±2 mg) — 데이터시트(90 µg/√Hz)와 맞다 |
| 온도 | 표본마다 raw −1948 ~ +13 (17.4 ~ 25.1 °C). 한 번 28.4 °C 가 나왔다 |
| 오류 경로 | 없는 주소 `0x6B` 읽기 → 실패, i2c 실패 수 +1. `imu acc 3` → Fail. `i2c recovery 1` 뒤 읽기 정상 |

## 4. 뜻하는 것 (64)

- **833 Hz 에서 한 표본씩 읽으면 버스의 35 % 를 쓴다** (426 µs × 833). 1.66 kHz 면 71 % 다. 61 의 "1.66 kHz 까지 놓치지 않기" 는 **칩 FIFO** 로 묶어 읽어야 한다. FIFO 는 64 에서 스트림 모듈과 함께 넣는다.
- INT1 은 6.66 kHz 에서도 수를 놓치지 않았다. ISR 이 하는 일은 수 하나 늘리기뿐이다.

## 5. 막혔던 지점

- HAL2 i2c 를 쓴 예전 프로젝트가 없었다. `HAL_I2C_Init(&h, HAL_I2C2)` → `HAL_I2C_SetConfig()` 순서와 클럭을 직접 켜야 한다는 것은 HAL 소스와 Arduino 코어(`twi.c`)에서 확인했다.
- TIMINGR 을 처음에 손으로 구하다가, 같은 HAL 패키지의 `stm32_utils_i2c` 를 쓰기로 했다 (사용자 제안). 상승 시간 가정에 따라 SDADEL · SCLDEL 이 갈려 손 계산은 틀리기 쉽다.
- 헤더를 처음에 `hw/driver/imu/` 에 뒀다(usb 를 따라). usb 는 TinyUSB 설정과 묶인 예외이고, 공개 헤더는 `common/hw/include` 다. lcd 모양으로 옮겼다.
- clang-format 이 `imu_driver_t` 의 함수 포인터 정렬을 풀어서 그 구조체만 `// clang-format off/on` 으로 감쌌다.
- 온도가 한 번 28 °C 로 튀어 히터(PA8)가 켜졌는지 의심했다. 이어서 잰 값이 19 ~ 22 °C 라 히터 때문은 아닌 것으로 본다. PA8 은 아직 설정하지 않았다(34).

## 6. 검증 방법

```
cmake --build build --target flash-cdc
i2c info          # TIMINGR 0x20B42D44, kernel 144000000 Hz
i2c scan 1        # 0x6A
imu info          # LSM6DS3TR-C, id 0x6A
imu rate          # drdy ≈ odr, read ≈ 426 us
imu odr 1660      # → imu rate 로 1663 Hz
imu read          # 보드를 기울여 가속도 축이 바뀌는지
imu odr 800       # OK, set 833 Hz
lsm6ds3tr info    # 칩 고유 설정 13 개
```

## 7. 다른 프로젝트는 칩 세부 설정을 어떻게 조율하나 (2026-12-13)

일반 IMU 계층과 칩 드라이버 사이에서 세부 설정(LPF · 성능 모드 · AAF · FIFO)을 어떻게 나누는지 다섯 곳을 원문으로 봤다. Zephyr 는 로컬 4.4 소스, 나머지는 GitHub 원문(PX4 `main`, ArduPilot · Betaflight `master`, Linux `master`)이다. 줄 번호는 그날 기준이다.

| | 세부 설정은 어디에 | 칩에 없는 값을 요청하면 | 결과를 어떻게 알리나 | 인터럽트 |
|---|---|---|---|---|
| **Zephyr** (`drivers/sensor/st/lsm6dso`) | 칩 devicetree 속성(`accel-pm` · `accel-lp-filter` · `drdy-pulsed` …, `st,lsm6dso-common.yaml`)으로 보드마다 고정. 실행 중에는 `SAMPLING_FREQUENCY` · `FULL_SCALE` 만 `attr_set`, 그 밖은 `-ENOTSUP`. 칩 고유 속성은 `SENSOR_ATTR_PRIV_START` 뒤 번호 | ODR 은 올림(`lsm6dso_freq_to_odr_val`: `freq <= map[i]`), 범위는 정확히 아니면 `-EINVAL` | 옛 API 는 드라이버가 SI 로 바꿔 줌(배율은 안 냄). 새 RTIO API(lsm6dsv16x)는 raw 표본 헤더에 `gyro_fs` · `accel_fs_idx` 를 실어 디코더가 풂 | 칩 드라이버, `trigger_set(DATA_READY)` 콜백 |
| **PX4** (`icm42688p`) | 드라이버 레지스터 표에 고정. AAF 만 드라이버 시작 옵션 `-B`(없는 값은 거부, 칩 기본 유지). 소프트웨어 LPF(`IMU_GYRO_CUTOFF`)는 일반 쪽 | ODR 은 8 kHz 고정. 요청 속도(`IMU_GYRO_RATEMAX`)는 FIFO 읽는 주기로 맞춤 | 드라이버가 `set_scale()` · `set_range()`. FIFO 메시지에 raw + `scale` + `dt` | 칩 드라이버 GPIO 콜백 → `ScheduleNow` |
| **ArduPilot** (`Invensensev3`) | 드라이버에 고정, 고른 까닭을 주석으로. 소프트웨어 LPF(`INS_GYRO_FILTER`)는 일반 쪽 | 배수로 받아 드라이버가 지원 값으로 좁힘 | 등록할 때 이름 속도를 알리고, **일반 쪽이 실제 표본 간격을 재서 고침**(±5 %). 배율은 드라이버가 곱해 SI 로 | 없음 (주기적으로 FIFO) |
| **Betaflight** (`accgyro`) | 일반 설정 하나 `gyro_hardware_lpf`(NORMAL · OPTION_1 …)를 칩마다 자기 표로 해석, 없으면 말없이 가까운 값. lsm6dso 는 무시하고 LPF1 335 Hz · 고성능 고정 | 칩별 고정 | `gyroDev_t` 칸(`scale` · `tempScale` · `gyroSampleRateHz`). **lsm6dso 는 칩의 실제 ODR 보정값(`INTERNAL_FREQ_FINE`)으로 덮어씀** | 칩 드라이버 EXTI |
| **Linux IIO** (`st_lsm6dsx`) | 거의 안 냄 (FIFO 수위 · 배치 속도만). devicetree 는 배선만 | ODR 은 올림(`st_lsm6dsx_check_odr`), 범위는 정확히 | sysfs 로 맞춘 값을 다시 읽음. **고를 수 있는 값 목록**(`sampling_frequency_available` · `*_scale_available`) | 칩 드라이버 FIFO 수위 IRQ |

정한 것:

- **세부 설정은 칩 파일에 둔다.** 다섯 곳 모두 그렇다. 보드마다 달라야 할 때만 `hw_def.h` 에 칩 이름으로(Zephyr devicetree 자리). 일반 API 에 LPF 같은 것을 억지로 일반화하지 않는다 — Betaflight 의 `gyro_hardware_lpf` 처럼 칩마다 뜻이 달라지고 말없이 바뀐다.
- **ODR 은 올리고 범위는 정확히** (Zephyr · Linux).
- **결과는 구조체 하나(`getConfig`)** — Betaflight `gyroDev_t` 와 가깝다. raw + 배율을 같이 내는 것은 PX4 FIFO 메시지 · Zephyr RTIO 와 같다.
- **인터럽트는 칩 드라이버** (Zephyr · PX4 · Betaflight · Linux).
- **CLI 는 다 연다.** 일반 API 로 내지 않는 것도 시험은 할 수 있어야 한다 — `lsm6ds3tr` 명령.

64 로 넘기는 것:

- 고를 수 있는 값 목록 (Linux IIO `*_available`) — GUI 가 칩을 모르고 고르기 칸을 그린다.
- 실제 표본 간격 (ArduPilot · Betaflight) — 833 Hz 설정에 실제 831 Hz. 스트림 · PC 필터는 `time_us` 로 잰 간격을 쓴다.

> 2026-12-13 (V261213R46): `i2c.h` 를 예전 판(nu40dk-kit · NUCLEO-C5 · STM32 프로젝트들 공통)으로 되돌리고 빠졌던 A16 · Data · Timeout 함수를 넣었다. CLI `i2c begin ch` 는 400 kHz, `i2c data` 로 `i2cWriteData` + `i2cReadData` 확인 ([14](14-common-api-review.md)).

## 확인 필요

- [ ] **FIFO** — 1.66 kHz 이상 스트림을 놓치지 않는지 (64)
- [ ] 축 방향 — 보드 위 실제 X · Y · Z 와 회로도 U11 배치. 정지 상태에서 Y 가 −1 g 로 나왔다(보드를 세워 둔 듯). 64 에서 기울여 맞춘다
- [ ] **자이로 · 온도 노이즈가 크다** — 원인 못 찾음. `imu noise 2000` (정지, 833 Hz, ±2000 dps · ±4 g) 으로 잰 표준편차:

  | 조건 | 가속도 x · y · z (µg) | 자이로 x · y · z (mdps) | 온도 std |
  |---|---|---|---|
  | PA8 떠 있음 (리셋 상태) | 2032 · 2749 · 3262 | 4971 · 7510 · 15983 | 2.6 °C |
  | PA8 출력 Low | 2096 · 2845 · 3596 | 4876 · 7228 · 15645 | 2.7 °C |
  | 히터 켬 (PA8 High) | 2854 · 5804 · 37912 | 3855 · 5408 · 9546 | 3.3 °C |
  | 자이로 끔 (CTRL2_G = 0) | 2956 · 3668 · 5086 | — | 2.5 °C |
  | I2C 100 kHz | 3633 · 4465 · 6657 | 4582 · 8493 · 13002 | 2.3 °C |

  **온도는 읽기 문제가 아니다** (2026-12-13, V261213R34, `imu dump 1000` @ 208 Hz 원시값): 온도는 4 표본마다(52 Hz, 데이터시트의 온도 갱신) 바뀌고, 바뀔 때마다 −940 ~ +2863 LSB 의 아무 값 (std 2.8 °C, 평균 25.45 °C 는 그럴듯). 256 의 배수 꼴(상 · 하위 바이트 어긋남)이 아니고, 갱신 사이에는 값이 그대로다 → 칩이 내는 온도 출력 자체가 잡음. 자이로를 꺼도 2.5 °C 로 같다 (위 표와 같음). 온도 · 자이로 · (조금) 가속도의 아날로그가 함께 흔들린다 — 칩 VDD 잡음이나 칩 자체. 펌웨어 설정으로는 더 못 가른다 (다른 보드 · 배터리 · 스코프)

  ODR 별 (`imu odr N` 뒤 `imu noise 1000`), 자이로 z: 52 Hz 1.0 · 104 Hz 1.7 · 208 Hz 3.7 · 416 Hz 6.7 · 833 Hz 15 · 1660 Hz 274 · 3330 Hz 623 dps. 온도 std 는 ODR 과 상관없이 2 ~ 3 °C.

  데이터시트 값(자이로 5 mdps/√Hz → 833 Hz 에서 약 0.1 dps)보다 50 ~ 150 배 크다. 백색 잡음이면 ODR 에 √ 로 늘어야 하는데 거의 비례로, 1.66 kHz 부터는 갑자기 커진다. 온도는 몇 초 사이 ±10 °C 로 움직일 수 없으니 실제 온도가 아니라 측정 잡음이다. 지운 것:
  1. ~~히터 PA8~~ — 회로도 6쪽: PA8 → R22 120 Ω → Q1 게이트, **R23 10 kΩ 풀다운**. 떠 있어도 히터는 꺼진다. 재 봐도 떠 있음 · Low 가 같다. 이제 `heaterInit` 이 Low 로 잡는다(`heater` 명령, PWM 은 34)
  2. ~~히터 전류(전원 부하)~~ — 켜도 노이즈가 늘지 않는다
  3. ~~I2C 버스 동작~~ — 100 kHz(버스 시간 4 배)에서도 같다
  4. ~~자이로 구동이 온도를 흔든다~~ — 자이로를 꺼도 온도 std 그대로
  5. ~~읽기~~ — 레지스터 맞음(CTRL1_XL `0x78` · CTRL2_G `0x7C` · CTRL3_C `0x44`), BDU 켬, 바이트 섞임 모양(±256)이 아니다
  6. ~~자이로 LPF1~~ — 조금 준다(±7 ~ 14 dps), 주원인 아님

  **진동(책상 위 스피커 음악)도 재 봤다**: 음악을 끄니 조금 줄었다(833 Hz 자이로 z 15 → 10 dps, 104 Hz 가속도 z 2.3 → 1.7 mg). 그러나 3330 Hz 자이로 z 는 여전히 413 dps 라 주원인이 아니다. `imu dump 2048` 로 원시 값을 받아 FFT 를 했다:
  - 833 Hz: 자이로는 170 · 238 · 368 · 405 Hz 근처에 넓게 퍼진다(큰 봉우리 4 개가 전력의 5 ~ 6 %). 팬 · 스피커 같은 기계 진동이면 몇 개 주파수에 몰려야 한다
  - 3330 Hz (읽기가 못 따라가 1663 Hz 로 받음): 자이로 전력의 67 ~ 90 % 이상이 815 Hz(나이퀴스트 바로 아래)에 몰린다. 표본마다 부호가 바뀐다(z: 5417, −4826, 4394, −4835 …, ±350 dps). 이 크기로 수백 Hz 를 흔드는 기계 진동은 없으니 전기적인 것이 접혀 들어온 것으로 본다
  - 온도는 약 16 표본(≈ 52 Hz, 온도 갱신 주기)마다 계단으로 바뀌고 한 계단이 2 °C(500 LSB) 정도다. 실제 온도가 아니라 온도 센서의 측정값이 튄다

  **다른 곳의 설정과 비교했다** (2026-12-13):
  - Zephyr (`st,lsm6dsl` 드라이버 — Seeed XIAO nRF52840 Sense · nRF54L15 보드가 이 칩에 쓴다): 리부트 → ID → 범위 · ODR → FIFO bypass → BDU · IF_INC → **고성능 모드 끔**(`XL_HM_MODE` · `G_HM_MODE` = 1). 고성능을 꺼 보니 833 Hz 는 같고, 104 Hz 에서는 자이로 z 1.7 → 11.8 dps 로 **나빠진다**(보통 모드는 필터가 약하다)
  - ST 예제 `lsm6ds3tr_c_read_data_polling.c`: ODR 12.5 Hz, ±2 g, ±2000 dps, 가속도 아날로그 BW 400 Hz, LPF2 ODR/100, 자이로 HPF 260 mHz + LPF1 strong. 833 Hz 에서 같은 필터(`bw0_xl` · `lpf2_xl_en` · `hpcf_xl 3` · `lpf1_sel_g` · `ftype 3`)를 켜면 가속도 x · z 는 0.3 · 0.7 mg 로 준다. 자이로는 그대로(z 13.7 dps)
  - Seeed Arduino 라이브러리(SparkFun 코드): 416 Hz, ±16 g, ±2000 dps, 가속도 BW 100 Hz. CTRL3 · 6 · 7 · 8 은 건드리지 않는다

  **USB 포트를 바꿨다** (허브로 보이는 `usbmodem1412301` → PC 직결로 보이는 `usbmodem141101`): 104 Hz 자이로 z 1.8 dps, 833 Hz 14.7 dps, 3330 Hz 612 dps, 온도 std 2.3 ~ 2.6 °C. 앞과 같다. PC 포트의 전원 · 접지 차이는 원인이 아니다.

  레지스터 설정 차이로는 자이로 노이즈가 없어지지 않는다. ST 예제가 12.5 Hz 로 도는 것은 이 잡음이 잘 드러나지 않는 조건이다.

  **회로도로 본 전원** (2026-12-13, 회로도 4 · 6쪽, 재 보지는 않음):
  - IMU VDD · VDDIO 가 한 줄로 묶여 3.3 V → 페라이트 비드 FB3 (120 Ω) → **C49 100 nF 하나**. 큰 커패시터가 없다. 데이터시트 권장 구성과는 아직 대조하지 않았다
  - 3.3 V 는 DC-DC TPS628438 (U1, 출력 4.7 µF × 2 + 100 nF). MODE 핀에 R3 249 kΩ — 절전(PFM) 모드라면 부하 따라 주파수가 바뀌는 리플이 비드 + 100 nF 를 지나간다. 넓게 퍼진 잡음 · 온도 · 자이로 · 가속도가 함께 흔들리는 것과 맞는다. R3 의 뜻은 TPS62843 데이터시트로 확인 필요
  - ~~배터리 없는 충전칩(SGM40567, U2)의 충전 반복~~ — 약하다. 반복하면 충전 LED(빨강 D2)가 깜빡여야 하는데 꺼져 있다(사용자 확인). 히터(VSYS 116 mA)를 켜도 자이로 잡음이 늘지 않은 것과도 맞는다. 배터리를 단 채 `imu noise` 를 재면 완전히 지울 수 있다
  - USB 를 꽂으면 TPS2116(U8)이 USB 쪽을 먼저 쓰므로 배터리를 달아도 IMU 전원 경로는 같다. 배터리만으로 재려면 USB 가 끊겨 데이터를 받을 길이 따로 있어야 한다
  - 가를 방법: C49 에 10 µF 덧대기, 또는 스코프로 C49 리플

  **어느 정도 수준인가** (데이터시트 고성능 모드 잡음 밀도 자이로 약 5 mdps/√Hz · 가속도 약 90 µg/√Hz, 대역 = ODR/2 로 셈):

  | 항목 | 조건 | 기대값 | 잰 값 | 배수 |
  |---|---|---|---|---|
  | 자이로 | 104 Hz | 약 0.04 dps | 0.5 ~ 1.8 dps | 15 ~ 50 배 |
  | 자이로 | 833 Hz | 약 0.1 dps | 4.5 ~ 14.7 dps | 45 ~ 150 배 |
  | 자이로 | 3330 Hz | 약 0.2 dps | 52 ~ 612 dps | 쓸 수 없음 |
  | 가속도 | 104 Hz | 약 0.65 mg | 0.6 ~ 2.0 mg | 1 ~ 3 배 (거의 정상) |
  | 가속도 | 833 Hz | 약 1.8 mg | 1.7 ~ 4.0 mg | 1 ~ 2 배 (거의 정상) |
  | 온도 | — | 0.01 °C 수준 | 2.3 °C | 표본 하나로는 못 씀 |

  쓰임으로 보면: 기울기(roll · pitch)는 가속도가 정상이라 보완 필터로 충분하다. yaw 는 104 Hz z 축이 약 0.25 dps/√Hz 라 잡음만으로 1 분에 약 2° 흐른다(정상 칩은 약 0.04°, 바이어스 흐름은 따로). 833 Hz 이상은 자세 계산에 그대로 쓰기 어렵고, 1.66 kHz 이상은 쓸 수 없다. 온도는 1 초(약 52 번 갱신) 평균이면 약 0.3 °C 라 느린 온도 보정에는 쓸 수 있다. **64 의 기본은 104 ~ 208 Hz + LPF** 로 둔다.

  **인터넷의 비슷한 사례** (2026-12-13 찾음, 원인 · 해결이 확인된 것은 없다):
  - [LSM6DSL gyro 800Hz noise](https://community.st.com/mems-sensors-48/lsm6dsl-gyro-800hz-noise-41739) (2021) — 가장 비슷하다. ODR 6664 Hz 에서 자이로 일부 축에 800 Hz 톤, ST 평가보드 약 1 dps · 작성자 보드 10 dps 이상. ST 직원: 센서 문제라면 플랫폼마다 다른 게 이상하다. 해결 없이 닫힘. 우리도 3330 Hz 에서 815 Hz 에 몰렸고, **보드에 따라 다르다**는 점이 "보드 안쪽" 의심과 맞는다
  - [LSM6DS3 very high noise issue](https://community.st.com/mems-sensors-48/lsm6ds3-very-high-noise-issue-101188) (2016) — 기대보다 100 배 이상. **출력 레지스터 대신 FIFO 로 읽으면 훨씬 덜했다**고 한다. 해결 없이 닫힘 → 64 에서 FIFO 읽기와 비교한다
  - [LSM6DSOX strange noise distribution](https://community.st.com/mems-sensors-48/strange-noise-distribution-for-gyro-data-from-lsm6dsox-119349) (2023) — ±220 근처로 튐, BDU 를 안 켜 바이트가 섞인 것. 우리는 BDU 를 켰고 모양도 달라 해당하지 않는다
  - [XIAO nRF52840 Sense bad gyroscope data](https://forum.seeedstudio.com/t/seeed-xiao-ble-nrf52840-sense-giving-bad-gyroscope-data/274134) · [Nordic DevZone LSM6DS3TR-C](https://devzone.nordicsemi.com/f/nordic-q-a/95910/slightly-incorrect-and-unstable-sensor-data-using-zephyr-sensor-api-with-accelerometer-gyro-lsm6ds3tr-c/405907) — 같은 칩, 정지 영점 −0.2 ~ −3 dps · 0.1 ~ 0.9 rad/s. 바이어스 이야기이고 표본마다 크게 흔들리는 보고는 아니다

  남은 의심: **보드 안쪽** — IMU 전원(DC-DC 리플 · 디커플링) 또는 칩 자체. 배터리로 도는 노트북에서도 재 보면 PC 전원을 완전히 뺄 수 있다. 같은 칩을 쓰는 다른 보드(XIAO nRF52840 Sense 등)와 비교하면 칩 · 보드 문제를 가를 수 있다.
  근거: 회로도상 VDD · VDDIO 가 VOUT_3V3(DC-DC) → 페라이트 FB3 120 Ω → 100 nF 하나뿐이다. 잡음이 높은 주파수에 몰려 있어 ODR 이 낮으면(디지털 필터가 좁으면) 줄어드는 모양과 맞는다. 오실로스코프로 IMU_VDD 를 보거나, 다른 XIAO C5 보드와 비교해야 한다. 칩 불량도 지우지 못했다.
- [ ] **ICM 계열과 실측 비교** (2026-12-13). 데이터시트 잡음 밀도만으로는 칩 사이 차이가 작다 — 지금 자이로가 15 ~ 150 배 벗어난 것은 칩 고르기로 설명되지 않는다:

  | 칩 | 자이로 | 가속도 | 출처 확인 |
  |---|---|---|---|
  | LSM6DS3TR-C (이 보드) | 약 5 mdps/√Hz | 약 90 µg/√Hz | 원문 표 다시 보지 못함. 형제 칩 LSM6DS3US 는 6 mdps/√Hz |
  | ICM-42670-P (stm32f412-kit · apm32e103-kit) | 약 7 mdps/√Hz | 약 100 µg/√Hz | 판매처 목록 값. 원문 DS-000451 로 확인 못함 |
  | ICM-42688-P | 2.8 mdps/√Hz | 65 (XY) · 70 (Z) µg/√Hz | [TDK 제품 페이지](https://invensense.tdk.com/products/icm-42688-p/) |

  할 일: stm32f412-kit 의 ICM-42670-P(LN, 400 Hz, LPF 53 Hz, ±2000 dps · ±2 g — `App/hw/src/imu/icm42670.c`)를 `imu noise` 와 같은 방법(정지, 1000 표본, 축마다 표준편차)으로 잰다. 기대값은 자이로 약 0.05 dps. 이 보드도 LPF 를 53 Hz 근처로 맞춰 같은 대역에서 다시 잰다 — 지금은 833 Hz 넓은 대역 그대로라 같은 칩이라도 2 ~ 4 배 거칠게 보인다.
- [ ] **히터를 켜면 가속도 z 평균이 2219 → 1090 LSB (약 −140 mg) 로 움직인다**. 끈 뒤에도 몇 초 동안 흔들린다(std 376 LSB). 열로 기판 · 패키지가 휘는 것으로 보인다(회로도의 "슬롯으로 잘라라" 배치 주석). 34 · 64b 의 온도 보정에서 다시 본다
- [ ] 6.66 kHz INT1 에서 CPU 부하 — 재지 않았다
- [ ] 확장 핀 I2C1(PB6 · PB7)은 아직 표에 없다. 붙일 장치가 생기면 채널을 더한다
- [ ] **기본 ODR 을 833 → 208 Hz 로 바꿨다** (64-1, 2026-12-13, 사용자 결정). 스트림 CPU 몫(833 Hz 37 %, 208 Hz 9 %)과 위의 자이로 잡음 때문. 이 문서의 표 · 결과는 833 Hz 기본일 때 잰 것이다. `imu_raw_t` 에 `drdy_us`(INT1 시각)와 `imuSetCallBack()` 을 더했다 ([64-imu-stream](64-imu-stream.md) 2 · 3절)
