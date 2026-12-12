#include "qspi.h"
#include "cli.h"
#include "stm32c5xx_ll_icache.h"


#ifdef _USE_HW_QSPI

/*
 * 외부 QSPI NOR 플래시 PY25Q128HA (16 MB) — XSPI1
 *
 *   PB10 NCS1 (AF9) · PB2 CLK (AF9) · PB1 IO0 (AF11) · PA5 IO1 (AF9) · PA7 IO2 (AF11) · PA6 IO3 (AF9)
 *   (AF 번호: Zephyr stm32c5(9-a)3c(e-g)ux-pinctrl.dtsi, 01-board.md 2절)
 *
 *   커널 클록 HCLK 144 MHz, CLK = 144 / (prescaler + 1) = 72 MHz.
 *   QE(상태 레지스터 2 bit 1)가 1 이면 4 선(0x6B 읽기 · 0x32 쓰기), 아니면 1 선(0x0B · 0x02).
 *   공장 출하 QE = 0 이다(30 에서 확인). init 에서 QE 를 휘발성으로만 켠다(0x50 → 0x31).
 *   비휘발성 상태 레지스터는 바꾸지 않는다 — 전원이 꺼지거나 칩 리셋(0x66 · 0x99)이면 0 으로 돌아간다.
 *
 *   간접 읽기는 HAL 이 1 바이트마다 FIFO 플래그를 기다려 약 2.1 MB/s 에서 막힌다(CPU).
 *   메모리 맵(0x9000_0000)은 35 MB/s 지만 켜고 끄는 데 약 2.6 ms 가 든다(4 KB 마다 켜고 끄면 1.5 MB/s).
 *   큰 범위는 qspiSetXipMode(true) 로 한 번 켜고 읽는다 (그동안 qspiRead 는 메모리 맵에서 복사한다).
 *   메모리 맵 중의 쓰기 · 지우기 · 리셋은 잠깐 풀고 끝나면 되돌린다 (stm32h563-core 와 같은 동작).
 */

#define QSPI_FLASH_SIZE         (16U * 1024U * 1024U)
#define QSPI_PAGE_SIZE          256U
#define QSPI_SECTOR_SIZE        (4U * 1024U)
#define QSPI_BLOCK_SIZE         (64U * 1024U)
#define QSPI_MMAP_ADDR          0x90000000U // 메모리 맵 모드에서 읽히는 주소

#define CMD_WRITE_ENABLE        0x06
#define CMD_VOL_SR_WRITE_ENABLE 0x50
#define CMD_READ_SR1            0x05
#define CMD_READ_SR2            0x35
#define CMD_READ_SR3            0x15
#define CMD_WRITE_SR2           0x31
#define CMD_READ_ID             0x9F
#define CMD_READ_UID            0x4B
#define CMD_READ_SFDP           0x5A
#define CMD_FAST_READ           0x0B
#define CMD_QUAD_OUT_READ       0x6B
#define CMD_PAGE_PROG           0x02
#define CMD_QUAD_PAGE_PROG      0x32
#define CMD_SECTOR_ERASE        0x20
#define CMD_BLOCK_ERASE         0xD8
#define CMD_CHIP_ERASE          0xC7
#define CMD_RESET_ENABLE        0x66
#define CMD_RESET               0x99

#define SR1_WIP                 0x01
#define SR1_WEL                 0x02
#define SR2_QE                  0x02

#define QSPI_PRESCALER_DEF      1U      // 144 / 2 = 72 MHz

#define TIMEOUT_CMD_MS          100U
#define TIMEOUT_PAGE_MS         10U
#define TIMEOUT_SECTOR_MS       1000U
#define TIMEOUT_BLOCK_MS        4000U
#define TIMEOUT_CHIP_MS         200000U


static bool              is_init   = false;
static bool              is_quad   = false;
static bool              is_mmap   = false;
static uint32_t          prescaler = QSPI_PRESCALER_DEF;
static hal_xspi_handle_t hxspi;
#ifdef _USE_HW_RTOS
static SemaphoreHandle_t mutex_lock = NULL; // 앱: cmd 스레드(다운로드) · 메인 루프(boot 확인) · CLI 가 같이 쓴다
#endif

#if CLI_USE(HW_QSPI)
static void cliCmd(cli_args_t *args);
#endif

static void qspiLock(void);
static void qspiUnlock(void);
static void qspiCmdInit(hal_xspi_regular_cmd_t *p_cmd, uint8_t inst);
static bool qspiCmdOnly(uint8_t inst);
static bool qspiReadReg(uint8_t inst, uint8_t *p_data, uint32_t length);
static bool qspiReadRegAddr(uint8_t inst, uint32_t addr, uint32_t dummy, uint8_t *p_data, uint32_t length);
static bool qspiReadStatus(uint8_t sr[3]);
static bool qspiWaitReady(uint32_t timeout_ms);
static bool qspiWriteEnable(void);
static bool qspiFlashReset(void);
static void qspiGpioInit(void);
static bool qspiSetup(uint32_t presc);
static bool qspiCheckRange(uint32_t addr, uint32_t length);
static bool qspiReadIndirect(uint32_t addr, uint8_t *p_data, uint32_t length);
static bool qspiProgramPage(uint32_t addr, const uint8_t *p_data, uint32_t length);
static bool qspiEraseUnit(uint8_t inst, uint32_t addr, uint32_t timeout_ms);
static void qspiIcacheInvalidate(void);
static bool qspiSetQuadVolatile(bool enable);
static bool qspiMmapSet(bool enable);
static bool qspiXipSuspend(void);
static void qspiXipResume(bool was_xip);




bool qspiInit(void)
{
  uint8_t id[3] = {0, };
  uint8_t sr[3] = {0, };

  is_init = false;
  is_mmap = false;

#ifdef _USE_HW_RTOS
  if (mutex_lock == NULL)
    mutex_lock = xSemaphoreCreateMutex();
#endif

  qspiGpioInit();

  HAL_RCC_XSPI1_SetKernelClkSource(HAL_RCC_XSPI1_CLK_SRC_HCLK);
  HAL_RCC_XSPI1_EnableClock();
  HAL_RCC_XSPI1_Reset();

  if (HAL_XSPI_Init(&hxspi, HAL_XSPI1) != HAL_OK) goto fail;
  if (!qspiSetup(prescaler)) goto fail;
  if (!qspiFlashReset()) goto fail;
  if (!qspiReadReg(CMD_READ_ID, id, 3)) goto fail;
  if (!qspiReadStatus(sr)) goto fail;

  // 0x00 · 0xFF 는 칩이 응답하지 않는 것
  if ((id[0] == 0x00 && id[1] == 0x00) || (id[0] == 0xFF && id[1] == 0xFF)) goto fail;

  is_quad = (sr[1] & SR2_QE) != 0;
  if (!is_quad)
  {
    qspiSetQuadVolatile(true);    // 실패하면 1 선으로 그대로 간다
    qspiReadStatus(sr);
  }
  is_init = true;

  logPrintf("[OK] qspiInit()\n");
  logPrintf("     id 0x%02X 0x%02X 0x%02X, sr 0x%02X 0x%02X 0x%02X, %s, %d MHz\n",
            id[0], id[1], id[2], sr[0], sr[1], sr[2], is_quad ? "quad" : "single",
            (int)(HAL_RCC_GetHCLKFreq() / (prescaler + 1) / 1000000U));

#if CLI_USE(HW_QSPI)
  cliAdd("qspi", cliCmd);
#endif
  return true;

fail:
  logPrintf("[E_] qspiInit()\n");
  logPrintf("     id 0x%02X 0x%02X 0x%02X\n", id[0], id[1], id[2]);
#if CLI_USE(HW_QSPI)
  cliAdd("qspi", cliCmd);
#endif
  return false;
}

bool qspiIsInit(void)
{
  return is_init;
}

bool qspiReset(void)
{
  bool    ret;
  bool    was_xip;
  uint8_t sr[3];

  if (!is_init) return false;

  qspiLock();
  was_xip = qspiXipSuspend();
  // 칩 리셋은 휘발성 QE 를 지운다 — 4 선이었으면 다시 켠다
  ret = qspiFlashReset();
  if (ret && is_quad)
  {
    ret = qspiSetQuadVolatile(true) && qspiReadStatus(sr) && (sr[1] & SR2_QE) != 0;
  }
  qspiXipResume(was_xip);
  qspiUnlock();
  return ret;
}

bool qspiGetInfo(qspi_info_t *p_info)
{
  memset(p_info, 0, sizeof(qspi_info_t));
  p_info->FlashSize          = QSPI_FLASH_SIZE;
  p_info->EraseSectorSize    = QSPI_SECTOR_SIZE;
  p_info->EraseSectorsNumber = QSPI_FLASH_SIZE / QSPI_SECTOR_SIZE;
  p_info->ProgPageSize       = QSPI_PAGE_SIZE;
  p_info->ProgPagesNumber    = QSPI_FLASH_SIZE / QSPI_PAGE_SIZE;

  if (is_init && !is_mmap)
  {
    qspiLock();
    qspiReadReg(CMD_READ_ID, p_info->device_id, 3);
    qspiUnlock();
  }
  return true;
}

bool qspiRead(uint32_t addr, uint8_t *p_data, uint32_t length)
{
  bool ret;

  if (!qspiCheckRange(addr, length)) return false;

  qspiLock();
  if (is_mmap)
  {
    memcpy(p_data, (const void *)(QSPI_MMAP_ADDR + addr), length);
    ret = true;
  }
  else
  {
    ret = qspiReadIndirect(addr, p_data, length);
  }
  qspiUnlock();
  return ret;
}

bool qspiWrite(uint32_t addr, uint8_t *p_data, uint32_t length)
{
  bool ret = true;
  bool was_xip;

  if (!qspiCheckRange(addr, length)) return false;

  qspiLock();
  was_xip = qspiXipSuspend();
  while (ret == true && length > 0)
  {
    // 페이지(256 B) 경계를 넘으면 페이지 처음으로 감겨 들어가므로 나눠 쓴다
    uint32_t len = QSPI_PAGE_SIZE - (addr % QSPI_PAGE_SIZE);
    if (len > length) len = length;

    ret = qspiProgramPage(addr, p_data, len);

    addr   += len;
    p_data += len;
    length -= len;
  }
  qspiXipResume(was_xip);
  qspiUnlock();
  return ret;
}

bool qspiErase(uint32_t addr, uint32_t length)
{
  uint32_t end;

  bool ret = true;

  if (!qspiCheckRange(addr, length)) return false;

  // 요청 범위를 포함하는 4 KB 섹터들을 지운다
  end  = addr + length;
  addr = addr - (addr % QSPI_SECTOR_SIZE);

  // 지우기 하나마다 잡고 놓는다. 큰 범위를 지우는 동안 다른 스레드(메인 루프의 확인 쓰기)가 오래 막히지 않게
  while (ret == true && addr < end)
  {
    bool was_xip;

    qspiLock();
    was_xip = qspiXipSuspend();
    if ((addr % QSPI_BLOCK_SIZE) == 0 && (end - addr) >= QSPI_BLOCK_SIZE)
    {
      ret   = qspiEraseUnit(CMD_BLOCK_ERASE, addr, TIMEOUT_BLOCK_MS);
      addr += QSPI_BLOCK_SIZE;
    }
    else
    {
      ret   = qspiEraseUnit(CMD_SECTOR_ERASE, addr, TIMEOUT_SECTOR_MS);
      addr += QSPI_SECTOR_SIZE;
    }
    qspiXipResume(was_xip);
    qspiUnlock();
  }
  return ret;
}

bool qspiEraseBlock(uint32_t block_addr)
{
  block_addr -= block_addr % QSPI_BLOCK_SIZE;

  if (!qspiCheckRange(block_addr, QSPI_BLOCK_SIZE)) return false;

  bool ret;
  bool was_xip;

  qspiLock();
  was_xip = qspiXipSuspend();
  ret     = qspiEraseUnit(CMD_BLOCK_ERASE, block_addr, TIMEOUT_BLOCK_MS);
  qspiXipResume(was_xip);
  qspiUnlock();
  return ret;
}

bool qspiEraseSector(uint32_t sector_addr)
{
  sector_addr -= sector_addr % QSPI_SECTOR_SIZE;

  if (!qspiCheckRange(sector_addr, QSPI_SECTOR_SIZE)) return false;

  bool ret;
  bool was_xip;

  qspiLock();
  was_xip = qspiXipSuspend();
  ret     = qspiEraseUnit(CMD_SECTOR_ERASE, sector_addr, TIMEOUT_SECTOR_MS);
  qspiXipResume(was_xip);
  qspiUnlock();
  return ret;
}

// 칩 전체 (16 MB). 펌웨어 슬롯까지 지운다 — CLI 에는 두지 않는다
bool qspiEraseChip(void)
{
  bool                   ret = false;
  bool                   was_xip;
  hal_xspi_regular_cmd_t cmd;

  if (!is_init) return false;

  qspiLock();
  was_xip = qspiXipSuspend();
  if (qspiWriteEnable())
  {
    qspiCmdInit(&cmd, CMD_CHIP_ERASE);
    if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) == HAL_OK)
      ret = qspiWaitReady(TIMEOUT_CHIP_MS);
  }
  qspiXipResume(was_xip);
  qspiUnlock();
  return ret;
}

// 바쁘지 않으면 (SR1 WIP = 0) true. 메모리 맵 중에는 명령을 보내지 않고 false
bool qspiGetStatus(void)
{
  uint8_t sr1 = 0;
  bool    ret;

  if (!is_init || is_mmap) return false;

  qspiLock();
  ret = qspiReadReg(CMD_READ_SR1, &sr1, 1) && (sr1 & SR1_WIP) == 0;
  qspiUnlock();
  return ret;
}

bool qspiEnableMemoryMappedMode(void)
{
  return qspiSetXipMode(true);
}

bool qspiSetXipMode(bool enable)
{
  bool ret;

  qspiLock();
  ret = qspiMmapSet(enable);
  qspiUnlock();
  return ret;
}

bool qspiGetXipMode(void)
{
  return is_mmap;
}

uint32_t qspiGetAddr(void)
{
  return QSPI_MMAP_ADDR;
}

uint32_t qspiGetLength(void)
{
  return QSPI_FLASH_SIZE;
}




// ---- 내부 함수 ----

bool qspiMmapSet(bool enable)
{
  hal_xspi_regular_cmd_t          cmd;
  hal_xspi_memory_mapped_config_t mmap;

  if (!is_init) return false;
  if (enable == is_mmap) return true;

  if (!enable)
  {
    if (HAL_XSPI_StopMemoryMappedMode(&hxspi) != HAL_OK) return false;
    is_mmap = false;
    return true;
  }

  qspiCmdInit(&cmd, is_quad ? CMD_QUAD_OUT_READ : CMD_FAST_READ);
  cmd.operation_type = HAL_XSPI_OPERATION_READ_CFG;
  cmd.addr_mode      = HAL_XSPI_ADDR_1LINE;
  cmd.data_mode      = is_quad ? HAL_XSPI_REGULAR_DATA_4LINES : HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.dummy_cycle    = 8;
  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;

  // 쓰기 설정도 채워 둔다 (메모리 맵으로 쓰지는 않는다)
  qspiCmdInit(&cmd, is_quad ? CMD_QUAD_PAGE_PROG : CMD_PAGE_PROG);
  cmd.operation_type = HAL_XSPI_OPERATION_WRITE_CFG;
  cmd.addr_mode      = HAL_XSPI_ADDR_1LINE;
  cmd.data_mode      = is_quad ? HAL_XSPI_REGULAR_DATA_4LINES : HAL_XSPI_REGULAR_DATA_1LINE;
  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;

  memset(&mmap, 0, sizeof(mmap));
  mmap.timeout_activation   = HAL_XSPI_TIMEOUT_DISABLE;
  mmap.timeout_period_cycle = 0;
  if (HAL_XSPI_StartMemoryMappedMode(&hxspi, &mmap) != HAL_OK) return false;

  qspiIcacheInvalidate();     // 지우기 · 쓰기 뒤 이전 내용이 캐시에서 읽히지 않게
  is_mmap = true;
  return true;
}

// 메모리 맵 중에는 명령을 보낼 수 없다. 잠깐 풀고 끝나면 되돌린다 (잠금 안에서 부른다)
bool qspiXipSuspend(void)
{
  if (!is_mmap) return false;
  return qspiMmapSet(false);
}

// 쓰기 · 지우기 뒤: 이전 메모리 맵 읽기가 캐시에 남지 않게 비우고, 켜져 있었으면 다시 켠다
void qspiXipResume(bool was_xip)
{
  qspiIcacheInvalidate();
  if (was_xip) qspiMmapSet(true);
}

void qspiLock(void)
{
#ifdef _USE_HW_RTOS
  if (mutex_lock != NULL)
    xSemaphoreTake(mutex_lock, portMAX_DELAY);
#endif
}

void qspiUnlock(void)
{
#ifdef _USE_HW_RTOS
  if (mutex_lock != NULL)
    xSemaphoreGive(mutex_lock);
#endif
}

void qspiCmdInit(hal_xspi_regular_cmd_t *p_cmd, uint8_t inst)
{
  memset(p_cmd, 0, sizeof(*p_cmd));

  p_cmd->operation_type                  = HAL_XSPI_OPERATION_COMMON_CFG;
  p_cmd->io_select                       = HAL_XSPI_IO_3_0;
  p_cmd->instruction                     = inst;
  p_cmd->instruction_mode                = HAL_XSPI_INSTRUCTION_1LINE;
  p_cmd->instruction_width               = HAL_XSPI_INSTRUCTION_8BIT;
  p_cmd->instruction_dtr_mode_status     = HAL_XSPI_INSTRUCTION_DTR_DISABLED;
  p_cmd->addr_mode                       = HAL_XSPI_ADDR_NONE;
  p_cmd->addr_width                      = HAL_XSPI_ADDR_24BIT;
  p_cmd->addr_dtr_mode_status            = HAL_XSPI_ADDR_DTR_DISABLED;
  p_cmd->alternate_bytes_mode            = HAL_XSPI_ALTERNATE_BYTES_NONE;
  p_cmd->alternate_bytes_width           = HAL_XSPI_ALTERNATE_BYTES_8BIT;
  p_cmd->alternate_bytes_dtr_mode_status = HAL_XSPI_ALTERNATE_BYTES_DTR_DISABLED;
  p_cmd->data_mode                       = HAL_XSPI_REGULAR_DATA_NONE;
  p_cmd->data_dtr_mode_status            = HAL_XSPI_DATA_DTR_DISABLED;
  p_cmd->dummy_cycle                     = 0;
  p_cmd->dqs_mode_status                 = HAL_XSPI_DQS_DISABLED;
}

bool qspiCmdOnly(uint8_t inst)
{
  hal_xspi_regular_cmd_t cmd;

  qspiCmdInit(&cmd, inst);
  return HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) == HAL_OK;
}

bool qspiReadReg(uint8_t inst, uint8_t *p_data, uint32_t length)
{
  hal_xspi_regular_cmd_t cmd;

  qspiCmdInit(&cmd, inst);
  cmd.data_mode = HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.size_byte = length;

  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;
  return HAL_XSPI_Receive(&hxspi, p_data, TIMEOUT_CMD_MS) == HAL_OK;
}

// 주소 + 더미가 붙는 1 선 읽기 (SFDP 0x5A, UID 0x4B)
bool qspiReadRegAddr(uint8_t inst, uint32_t addr, uint32_t dummy, uint8_t *p_data, uint32_t length)
{
  hal_xspi_regular_cmd_t cmd;

  qspiCmdInit(&cmd, inst);
  cmd.addr        = addr;
  cmd.addr_mode   = HAL_XSPI_ADDR_1LINE;
  cmd.data_mode   = HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.dummy_cycle = dummy;
  cmd.size_byte   = length;

  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;
  return HAL_XSPI_Receive(&hxspi, p_data, TIMEOUT_CMD_MS) == HAL_OK;
}

bool qspiReadStatus(uint8_t sr[3])
{
  if (!qspiReadReg(CMD_READ_SR1, &sr[0], 1)) return false;
  if (!qspiReadReg(CMD_READ_SR2, &sr[1], 1)) return false;
  if (!qspiReadReg(CMD_READ_SR3, &sr[2], 1)) return false;
  return true;
}

// WIP 가 0 이 될 때까지 XSPI 자동 폴링
bool qspiWaitReady(uint32_t timeout_ms)
{
  hal_xspi_regular_cmd_t cmd;
  hal_xspi_auto_polling_config_t poll;

  qspiCmdInit(&cmd, CMD_READ_SR1);
  cmd.data_mode = HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.size_byte = 1;
  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;

  memset(&poll, 0, sizeof(poll));
  poll.match_value           = 0;
  poll.match_mask            = SR1_WIP;
  poll.match_mode            = HAL_XSPI_MATCH_MODE_AND;
  poll.automatic_stop_status = HAL_XSPI_AUTOMATIC_STOP_ENABLED;
  poll.interval_cycle        = 32;

  return HAL_XSPI_ExecRegularAutoPoll(&hxspi, &poll, timeout_ms) == HAL_OK;
}

bool qspiWriteEnable(void)
{
  hal_xspi_regular_cmd_t cmd;
  hal_xspi_auto_polling_config_t poll;

  if (!qspiCmdOnly(CMD_WRITE_ENABLE)) return false;

  qspiCmdInit(&cmd, CMD_READ_SR1);
  cmd.data_mode = HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.size_byte = 1;
  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;

  memset(&poll, 0, sizeof(poll));
  poll.match_value           = SR1_WEL;
  poll.match_mask            = SR1_WEL;
  poll.match_mode            = HAL_XSPI_MATCH_MODE_AND;
  poll.automatic_stop_status = HAL_XSPI_AUTOMATIC_STOP_ENABLED;
  poll.interval_cycle        = 16;

  return HAL_XSPI_ExecRegularAutoPoll(&hxspi, &poll, TIMEOUT_CMD_MS) == HAL_OK;
}

bool qspiFlashReset(void)
{
  if (!qspiCmdOnly(CMD_RESET_ENABLE)) return false;
  if (!qspiCmdOnly(CMD_RESET)) return false;
  delay(1);     // tRST 30 us 이상
  return true;
}

void qspiGpioInit(void)
{
  hal_gpio_config_t gpio_config;

  HAL_RCC_GPIOA_EnableClock();
  HAL_RCC_GPIOB_EnableClock();

  gpio_config.mode        = HAL_GPIO_MODE_ALTERNATE;
  gpio_config.pull        = HAL_GPIO_PULL_NO;
  gpio_config.speed       = HAL_GPIO_SPEED_FREQ_VERY_HIGH;
  gpio_config.output_type = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.init_state  = HAL_GPIO_PIN_RESET;

  gpio_config.alternate = HAL_GPIO_AF9_XSPI1_NCS1;   // PB10 NCS
  HAL_GPIO_Init(HAL_GPIOB, HAL_GPIO_PIN_10, &gpio_config);
  gpio_config.alternate = HAL_GPIO_AF9_XSPI1_CLK;    // PB2 CLK
  HAL_GPIO_Init(HAL_GPIOB, HAL_GPIO_PIN_2, &gpio_config);
  gpio_config.alternate = HAL_GPIO_AF11_XSPI1_IO0;   // PB1 IO0
  HAL_GPIO_Init(HAL_GPIOB, HAL_GPIO_PIN_1, &gpio_config);
  gpio_config.alternate = HAL_GPIO_AF9_XSPI1_IO1;    // PA5 IO1
  HAL_GPIO_Init(HAL_GPIOA, HAL_GPIO_PIN_5, &gpio_config);
  gpio_config.alternate = HAL_GPIO_AF11_XSPI1_IO2;   // PA7 IO2
  HAL_GPIO_Init(HAL_GPIOA, HAL_GPIO_PIN_7, &gpio_config);
  gpio_config.alternate = HAL_GPIO_AF9_XSPI1_IO3;    // PA6 IO3
  HAL_GPIO_Init(HAL_GPIOA, HAL_GPIO_PIN_6, &gpio_config);
}

bool qspiSetup(uint32_t presc)
{
  hal_xspi_config_t config;

  memset(&config, 0, sizeof(config));
  config.memory.mode           = HAL_XSPI_MEMORY_SINGLE;
  config.memory.type           = HAL_XSPI_MEMORY_TYPE_MICRON;
  config.memory.size_bit       = HAL_XSPI_MEMORY_SIZE_128MBIT;
  config.memory.wrap_size_byte = HAL_XSPI_WRAP_NOT_SUPPORTED;
  config.memory.cs_boundary    = HAL_XSPI_CS_BOUNDARY_NONE;

  config.timing.clk_prescaler         = presc;
  config.timing.shift                 = HAL_XSPI_SAMPLE_SHIFT_HALFCYCLE;
  config.timing.hold                  = HAL_XSPI_DELAY_HOLD_NONE;
  config.timing.cs_high_time_cycle    = 2;      // tSHSL 20 ns 이상
  config.timing.cs_refresh_time_cycle = 0;
  config.timing.dlyb_state            = HAL_XSPI_DLYB_BYPASS;

  if (HAL_XSPI_SetConfig(&hxspi, &config) != HAL_OK) return false;

  prescaler = presc;
  return true;
}

bool qspiCheckRange(uint32_t addr, uint32_t length)
{
  if (!is_init) return false;
  if (length == 0) return false;
  if (addr >= QSPI_FLASH_SIZE) return false;
  if (length > QSPI_FLASH_SIZE - addr) return false;
  return true;
}

bool qspiReadIndirect(uint32_t addr, uint8_t *p_data, uint32_t length)
{
  hal_xspi_regular_cmd_t cmd;

  qspiCmdInit(&cmd, is_quad ? CMD_QUAD_OUT_READ : CMD_FAST_READ);
  cmd.addr        = addr;
  cmd.addr_mode   = HAL_XSPI_ADDR_1LINE;
  cmd.data_mode   = is_quad ? HAL_XSPI_REGULAR_DATA_4LINES : HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.dummy_cycle = 8;
  cmd.size_byte   = length;

  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;
  return HAL_XSPI_Receive(&hxspi, p_data, 1000) == HAL_OK;
}

bool qspiProgramPage(uint32_t addr, const uint8_t *p_data, uint32_t length)
{
  hal_xspi_regular_cmd_t cmd;

  if (!qspiWriteEnable()) return false;

  qspiCmdInit(&cmd, is_quad ? CMD_QUAD_PAGE_PROG : CMD_PAGE_PROG);
  cmd.addr      = addr;
  cmd.addr_mode = HAL_XSPI_ADDR_1LINE;
  cmd.data_mode = is_quad ? HAL_XSPI_REGULAR_DATA_4LINES : HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.size_byte = length;

  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;
  if (HAL_XSPI_Transmit(&hxspi, p_data, TIMEOUT_CMD_MS) != HAL_OK) return false;

  return qspiWaitReady(TIMEOUT_PAGE_MS);
}

bool qspiEraseUnit(uint8_t inst, uint32_t addr, uint32_t timeout_ms)
{
  hal_xspi_regular_cmd_t cmd;

  if (!qspiWriteEnable()) return false;

  qspiCmdInit(&cmd, inst);
  cmd.addr      = addr;
  cmd.addr_mode = HAL_XSPI_ADDR_1LINE;
  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;

  return qspiWaitReady(timeout_ms);
}

void qspiIcacheInvalidate(void)
{
  if (LL_ICACHE_IsEnabled(ICACHE) == 0U) return;
  LL_ICACHE_Invalidate(ICACHE);
  while (LL_ICACHE_IsActiveFlag_BUSY(ICACHE) != 0U) {}
  LL_ICACHE_ClearFlag_BSYEND(ICACHE);
}

// QE 를 휘발성으로 켠다 (0x50 → 0x31). 전원이 꺼지면 원래대로
bool qspiSetQuadVolatile(bool enable)
{
  uint8_t sr[3];
  uint8_t sr2;
  hal_xspi_regular_cmd_t cmd;

  if (!qspiReadStatus(sr)) return false;
  sr2 = enable ? (sr[1] | SR2_QE) : (sr[1] & ~SR2_QE);

  if (!qspiCmdOnly(CMD_VOL_SR_WRITE_ENABLE)) return false;

  qspiCmdInit(&cmd, CMD_WRITE_SR2);
  cmd.data_mode = HAL_XSPI_REGULAR_DATA_1LINE;
  cmd.size_byte = 1;
  if (HAL_XSPI_SendRegularCmd(&hxspi, &cmd, TIMEOUT_CMD_MS) != HAL_OK) return false;
  if (HAL_XSPI_Transmit(&hxspi, &sr2, TIMEOUT_CMD_MS) != HAL_OK) return false;
  if (!qspiWaitReady(TIMEOUT_CMD_MS)) return false;

  if (!qspiReadStatus(sr)) return false;
  is_quad = (sr[1] & SR2_QE) != 0;
  return is_quad == enable;
}




#if CLI_USE(HW_QSPI)
static void qspiCycleInit(void)
{
  DCB->DEMCR |= DCB_DEMCR_TRCENA_Msk;
  DWT->CYCCNT = 0;
  DWT->CTRL  |= DWT_CTRL_CYCCNTENA_Msk;
}

static uint32_t qspiCycleToUs(uint32_t cycles)
{
  return cycles / (SystemCoreClock / 1000000U);
}

static uint32_t qspiKbps(uint32_t bytes, uint32_t us)
{
  return (uint32_t)((uint64_t)bytes * 1000U / (us + 1U));    // KB/s (1000 B 단위)
}

static uint32_t qspiPatternWord(uint32_t addr, uint32_t seed)
{
  return (addr * 2654435761U) ^ seed;
}

static uint32_t bench_buf[4096 / 4];

/*
 * 64 KB 블록 하나로 지우기 · 쓰기 · 읽기 시간을 잰다. 끝나면 블록은 지워진 상태로 남는다.
 *   빈 블록 지우기 → 64 KB 쓰기 → 간접 읽기 · 메모리 맵 읽기 + 검증
 *   → 데이터가 있는 4 KB 섹터 지우기 → 데이터가 있는 64 KB 블록 지우기 → 빈칸 확인
 */
static bool qspiBenchWrite(uint32_t addr, uint32_t seed, uint32_t *p_cycle)
{
  bool ok = true;
  uint32_t c0;

  *p_cycle = 0;
  for (uint32_t off = 0; off < QSPI_BLOCK_SIZE && ok; off += sizeof(bench_buf))
  {
    for (uint32_t i = 0; i < sizeof(bench_buf) / 4; i++)
      bench_buf[i] = qspiPatternWord(addr + off + i * 4, seed);
    c0 = DWT->CYCCNT;
    ok = qspiWrite(addr + off, (uint8_t *)bench_buf, sizeof(bench_buf));
    *p_cycle += DWT->CYCCNT - c0;
  }
  return ok;
}

static bool qspiBenchRead(uint32_t addr, uint32_t seed, bool indirect, uint32_t *p_cycle, uint32_t *p_diff)
{
  bool ok = true;
  uint32_t c0;

  *p_cycle = 0;
  *p_diff  = 0;
  for (uint32_t off = 0; off < QSPI_BLOCK_SIZE && ok; off += sizeof(bench_buf))
  {
    c0 = DWT->CYCCNT;
    if (indirect) ok = qspiReadIndirect(addr + off, (uint8_t *)bench_buf, sizeof(bench_buf));
    else          ok = qspiRead(addr + off, (uint8_t *)bench_buf, sizeof(bench_buf));
    *p_cycle += DWT->CYCCNT - c0;
    for (uint32_t i = 0; i < sizeof(bench_buf) / 4; i++)
      if (bench_buf[i] != (seed ? qspiPatternWord(addr + off + i * 4, seed) : 0xFFFFFFFFU)) (*p_diff)++;
  }
  return ok;
}

static void qspiBenchBlock(uint32_t addr)
{
  uint32_t c0, c, diff;
  uint32_t seed;
  bool ok;

  qspiCycleInit();
  seed = (uint32_t)HAL_GetTick() * 7919U + 1U;

  cliPrintf("block     : 0x%06X, %s, CLK %d MHz\n", (int)addr, is_quad ? "quad" : "single",
            (int)(HAL_RCC_GetHCLKFreq() / (prescaler + 1) / 1000000U));

  c0 = DWT->CYCCNT;
  ok = qspiEraseUnit(CMD_BLOCK_ERASE, addr, TIMEOUT_BLOCK_MS);
  c  = DWT->CYCCNT - c0;
  cliPrintf("erase 64K : %s %7d us  (blank block)\n", ok ? "OK  " : "FAIL", (int)qspiCycleToUs(c));
  if (!ok) return;

  ok = qspiBenchWrite(addr, seed, &c);
  cliPrintf("write 64K : %s %7d us  %d KB/s (page %d us)\n", ok ? "OK  " : "FAIL", (int)qspiCycleToUs(c),
            (int)qspiKbps(QSPI_BLOCK_SIZE, qspiCycleToUs(c)), (int)(qspiCycleToUs(c) / (QSPI_BLOCK_SIZE / QSPI_PAGE_SIZE)));
  if (!ok) return;

  ok = qspiBenchRead(addr, seed, true, &c, &diff);
  cliPrintf("read      : %s %7d us  %d KB/s, verify %d words differ\n", ok ? "OK  " : "FAIL", (int)qspiCycleToUs(c),
            (int)qspiKbps(QSPI_BLOCK_SIZE, qspiCycleToUs(c)), (int)diff);
  if (!ok) return;

  if (qspiSetXipMode(true))
  {
    volatile const uint32_t *p   = (volatile const uint32_t *)(QSPI_MMAP_ADDR + addr);
    uint32_t                 sum = 0;

    diff = 0;
    c0   = DWT->CYCCNT;
    for (uint32_t i = 0; i < QSPI_BLOCK_SIZE / 4; i++)
      sum += p[i];
    c = DWT->CYCCNT - c0;
    for (uint32_t i = 0; i < QSPI_BLOCK_SIZE / 4; i++)
      if (p[i] != qspiPatternWord(addr + i * 4, seed)) diff++;
    qspiSetXipMode(false);
    cliPrintf("mmap 64K  : OK   %7d us  %d KB/s, verify %d words differ (sum %08X)\n", (int)qspiCycleToUs(c),
              (int)qspiKbps(QSPI_BLOCK_SIZE, qspiCycleToUs(c)), (int)diff, (unsigned)sum);
  }
  else
  {
    cliPrintf("mmap 64K  : FAIL (start)\n");
  }

  c0 = DWT->CYCCNT;
  ok = qspiEraseUnit(CMD_SECTOR_ERASE, addr, TIMEOUT_SECTOR_MS);
  c  = DWT->CYCCNT - c0;
  cliPrintf("erase 4K  : %s %7d us  (written sector)\n", ok ? "OK  " : "FAIL", (int)qspiCycleToUs(c));
  if (!ok) return;

  c0 = DWT->CYCCNT;
  ok = qspiEraseUnit(CMD_BLOCK_ERASE, addr, TIMEOUT_BLOCK_MS);
  c  = DWT->CYCCNT - c0;
  cliPrintf("erase 64K : %s %7d us  (written block)\n", ok ? "OK  " : "FAIL", (int)qspiCycleToUs(c));
  if (!ok) return;

  ok = qspiBenchRead(addr, 0, false, &c, &diff);
  cliPrintf("blank     : %s\n", (ok && diff == 0) ? "OK" : "FAIL");
}

static void qspiPrintSfdp(void)
{
  uint8_t hdr[16];
  uint8_t param[64];
  uint32_t ptr, len;

  if (!qspiReadRegAddr(CMD_READ_SFDP, 0, 8, hdr, sizeof(hdr)))
  {
    cliPrintf("sfdp read fail\n");
    return;
  }
  cliPrintf("signature : %c%c%c%c, rev %d.%d\n", hdr[0], hdr[1], hdr[2], hdr[3], hdr[5], hdr[4]);
  if (memcmp(hdr, "SFDP", 4) != 0) return;

  // 첫 파라미터 헤더 = JEDEC 기본 표
  len = hdr[11] * 4U;
  ptr = hdr[12] | (hdr[13] << 8) | (hdr[14] << 16);
  if (len > sizeof(param)) len = sizeof(param);
  if (!qspiReadRegAddr(CMD_READ_SFDP, ptr, 8, param, len)) return;

  uint32_t dw[16] = {0, };
  for (uint32_t i = 0; i < len / 4; i++)
    dw[i] = param[i * 4] | (param[i * 4 + 1] << 8) | (param[i * 4 + 2] << 16) | ((uint32_t)param[i * 4 + 3] << 24);

  cliPrintf("basic tbl : ptr 0x%06X, %d dwords\n", (int)ptr, (int)(len / 4));
  cliPrintf("density   : %d Mbit\n", (int)((dw[1] + 1U) / (1024U * 1024U)));
  cliPrintf("4K erase  : %s (cmd 0x%02X)\n", (dw[0] & 0x03) == 0x01 ? "yes" : "no", (int)((dw[0] >> 8) & 0xFF));
  for (int i = 0; i < 4; i++)
  {
    uint32_t v = (i < 2) ? dw[7] : dw[8];
    uint8_t sz = (v >> ((i % 2) * 16)) & 0xFF;
    uint8_t op = (v >> ((i % 2) * 16 + 8)) & 0xFF;
    if (sz) cliPrintf("erase t%d  : %d KB, cmd 0x%02X\n", i + 1, (int)((1U << sz) / 1024U), op);
  }
  if (len >= 15 * 4)
  {
    cliPrintf("page size : %d B\n", (int)(1U << ((dw[10] >> 4) & 0x0F)));
    cliPrintf("QE req    : %d (dw15[22:20]; 1/4/5 = SR2 bit1)\n", (int)((dw[14] >> 20) & 0x07));
  }
  cliPrintf("1-1-4 read: %s, cmd 0x%02X, dummy %d\n", (dw[0] & (1U << 22)) ? "yes" : "no",
            (int)((dw[2] >> 24) & 0xFF), (int)((dw[2] >> 16) & 0x1F));
}

void cliCmd(cli_args_t *args)
{
  bool ret = false;
  uint32_t addr, length;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    qspi_info_t info;
    uint8_t uid[16];

    cliPrintf("init      : %s\n", is_init ? "OK" : "FAIL");
    cliPrintf("mmap      : %s (0x%08X)\n", is_mmap ? "on" : "off", (int)QSPI_MMAP_ADDR);
    if (qspiGetInfo(&info) && is_init && !is_mmap)
    {
      uint8_t sr[3] = {
        0,
      };

      qspiReadStatus(sr);
      cliPrintf("jedec id  : 0x%02X 0x%02X 0x%02X\n", info.device_id[0], info.device_id[1], info.device_id[2]);
      cliPrintf("size      : %d KB\n", (int)(info.FlashSize / 1024));
      cliPrintf("status    : SR1 0x%02X, SR2 0x%02X (QE %d), SR3 0x%02X\n",
                sr[0], sr[1], (sr[1] & SR2_QE) ? 1 : 0, sr[2]);
      cliPrintf("mode      : %s\n", is_quad ? "quad (0x6B read, 0x32 write)" : "single (0x0B read, 0x02 write)");
      cliPrintf("clock     : %d MHz (prescaler %d)\n", (int)(HAL_RCC_GetHCLKFreq() / (prescaler + 1) / 1000000U), (int)prescaler);
      if (qspiReadRegAddr(CMD_READ_UID, 0, 8, uid, sizeof(uid)))
      {
        cliPrintf("unique id : ");
        for (int i = 0; i < 16; i++)
          cliPrintf("%02X", uid[i]);
        cliPrintf("\n");
      }
    }
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "init"))
  {
    cliPrintf("qspiInit() : %s\n", qspiInit() ? "OK" : "FAIL");
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "sfdp"))
  {
    if (is_init && !is_mmap) qspiPrintSfdp();
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "clk"))
  {
    // prescaler: 144 / (n + 1) MHz
    uint32_t n = (uint32_t)args->getData(1);
    if (n > 255) n = 255;
    cliPrintf("prescaler %d : %s, %d MHz\n", (int)n, (!is_mmap && qspiSetup(n)) ? "OK" : "FAIL",
              (int)(HAL_RCC_GetHCLKFreq() / (prescaler + 1) / 1000000U));
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "quad"))
  {
    bool on = args->isStr(1, "on");
    if (is_init && !is_mmap)
      cliPrintf("QE (volatile) %s : %s\n", on ? "on" : "off", qspiSetQuadVolatile(on) ? "OK" : "FAIL");
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "read"))
  {
    uint8_t buf[16];
    addr   = (uint32_t)args->getData(1);
    length = (uint32_t)args->getData(2);

    for (uint32_t i = 0; i < length; i += 16)
    {
      uint32_t len = (length - i) > 16 ? 16 : (length - i);
      if (!qspiRead(addr + i, buf, len))
      {
        cliPrintf("read fail 0x%06X\n", (int)(addr + i));
        break;
      }
      cliPrintf("0x%06X :", (int)(addr + i));
      for (uint32_t j = 0; j < len; j++) cliPrintf(" %02X", buf[j]);
      cliPrintf("\n");
    }
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "blank"))
  {
    // 범위가 모두 0xFF 인지 (쓰기 시험 전에 확인용)
    uint32_t not_ff = 0, first = 0xFFFFFFFFU;
    bool ok = true;
    addr   = (uint32_t)args->getData(1);
    length = (uint32_t)args->getData(2);

    for (uint32_t off = 0; off < length && ok; off += sizeof(bench_buf))
    {
      uint32_t len = (length - off) > sizeof(bench_buf) ? sizeof(bench_buf) : (length - off);
      ok = qspiRead(addr + off, (uint8_t *)bench_buf, len);
      for (uint32_t i = 0; i < len && ok; i++)
      {
        if (((uint8_t *)bench_buf)[i] != 0xFF)
        {
          if (first == 0xFFFFFFFFU) first = addr + off + i;
          not_ff++;
        }
      }
    }
    if (!ok) cliPrintf("read fail\n");
    else if (not_ff == 0) cliPrintf("0x%06X + %d : blank\n", (int)addr, (int)length);
    else cliPrintf("0x%06X + %d : %d bytes not 0xFF (first 0x%06X)\n", (int)addr, (int)length, (int)not_ff, (int)first);
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "erase"))
  {
    addr   = (uint32_t)args->getData(1);
    length = (uint32_t)args->getData(2);
    cliPrintf("erase 0x%06X + %d : %s\n", (int)addr, (int)length, qspiErase(addr, length) ? "OK" : "FAIL");
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "write"))
  {
    uint32_t data;
    addr = (uint32_t)args->getData(1);
    data = (uint32_t)args->getData(2);
    cliPrintf("write 0x%06X <- 0x%08X : %s\n", (int)addr, (int)data, qspiWrite(addr, (uint8_t *)&data, 4) ? "OK" : "FAIL");
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "bench"))
  {
    addr = (uint32_t)args->getData(1);
    if (!is_init || is_mmap || (addr % QSPI_BLOCK_SIZE) != 0 || addr >= QSPI_FLASH_SIZE)
      cliPrintf("addr must be a 64 KB block in 0 ~ 0x%06X\n", (int)(QSPI_FLASH_SIZE - QSPI_BLOCK_SIZE));
    else
      qspiBenchBlock(addr);
    ret = true;
  }

  if (!ret)
  {
    cliPrintf("qspi info\n");
    cliPrintf("qspi init\n");
    cliPrintf("qspi sfdp\n");
    cliPrintf("qspi clk <prescaler>        (144 / (n + 1) MHz)\n");
    cliPrintf("qspi quad on|off            (QE volatile)\n");
    cliPrintf("qspi read <addr> <len>\n");
    cliPrintf("qspi blank <addr> <len>\n");
    cliPrintf("qspi erase <addr> <len>\n");
    cliPrintf("qspi write <addr> <data32>\n");
    cliPrintf("qspi bench <64K block addr>\n");
  }
}
#endif

#endif
