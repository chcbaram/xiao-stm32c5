#include "can.h"
#include "qbuffer.h"
#include "cli.h"


#ifdef _USE_HW_CAN


/*
 * CAN-FD (32) — stm32g4-fdcan 의 can.c 를 HAL2 로 옮긴 것. 공용 API · 동작 · CLI 는 G4 와 같게 둔다.
 *
 *   FDCAN2 + TCAN3403: PB5 RX · PB13 TX (AF9), 종단 120 Ω (JP1). STB(PB14) 는 gpio 의 CAN_STB (기본 동작) — 여기서는 건드리지 않는다.
 *   커널 클럭: PSI 160 MHz (HSE 48 MHz 기준) ÷ 2 = PSIK 80 MHz — G4 와 같은 80 MHz 라 비트율 표를 그대로 쓴다.
 *   시각: FDCAN 외부 시각 = TIM2 아래 16 비트 (G4 는 TIM3). TIM2 는 bsp 의 micros 라 여기서 건드리지 않는다.
 *   이 보드 확장: CAN_LOOPBACK_EXT, CLI can test.
 */


#define CAN_ERR_REC_MAX 16 // 프로토콜 오류 기록 칸 (초당 1,000 개, 짧게 몰리면 이만큼)
#define CAN_TX_PEND_MAX 4  // 송신 확인: 나가기를 기다리는 프레임 사본 (송신 FIFO 3 칸보다 하나 많게)

#define CAN_KERNEL_HZ   80000000U



typedef struct
{
  uint32_t prescaler;
  uint32_t sjw;
  uint32_t tseg1;
  uint32_t tseg2;
} can_baud_cfg_t;

typedef struct
{
  bool is_init;
  bool is_open;

  uint32_t err_code;
  uint8_t  state;
  uint32_t recovery_cnt;

  uint32_t q_rx_full_cnt;
  uint32_t q_tx_full_cnt;
  uint32_t fifo_full_cnt;
  uint32_t fifo_lost_cnt;

  uint32_t   fifo_idx;
  uint32_t   enable_int;
  CanMode_t  mode;
  CanFrame_t frame;
  CanBaud_t  baud;
  CanBaud_t  baud_data;

  uint32_t rx_cnt;
  uint32_t tx_cnt;
  uint32_t tx_ok_cnt;   // 실제로 나간 수 (송신 확인)
  uint32_t tx_fail_cnt; // 취소 · one-shot 실패로 못 나간 수

  // 열 때 옵션 (canSetOption). 기본값은 예전 동작: 재전송 끔, bus-off 자동 복구.
  bool auto_retransmit;
  bool auto_recovery;
  // 송신 확인: 나간 프레임을 그 시각으로 받은 큐에 넣는다 (canSetTxConfirm)
  bool tx_confirm;
  // 직접 정한 비트 타이밍 (canSetTiming). 있으면 열 때 표 대신 쓴다
  bool         use_timing;
  can_timing_t timing;

  // 버스 상태 (canGetBusStatus). PSR 을 읽으면 LEC 가 지워지므로 마지막 오류를 따로 둔다.
  uint8_t  last_lec;
  uint8_t  last_dlec;
  uint32_t err_total;

  hal_fdcan_handle_t hfdcan;
  bool (*handler)(uint8_t ch, CanEvent_t evt, can_msg_t *arg);

  qbuffer_t q_msg;
  can_msg_t can_msg[CAN_MSG_RX_BUF_MAX];
} can_tbl_t;


#if CLI_USE(HW_CAN)
static void cliCmd(cli_args_t *args);
#endif
static void     canRecovery(uint8_t ch);
static void     canRxFifoCallback(uint8_t ch, hal_fdcan_handle_t *hfdcan);
static void     canInfoPrint(uint8_t ch);
static void     canErrUpdate(uint8_t ch);
static void     canTimeInit(void);
static void     canErrRecord(uint8_t ch, uint8_t phase);
static uint32_t canTs32(uint16_t ts);
static bool     canClockInit(void);
static void     canMspInit(uint8_t ch);
static void     canMspDeInit(uint8_t ch);


// clang-format off
// SJW 는 phase_seg2 를 넘지 않게 (ISO 11898-1). 예전에는 8 이었다
static const can_baud_cfg_t can_baud_cfg_80m_normal[] =
    {
        {50, 2, 13, 2}, // 100K, 87.5%
        {40, 2, 13, 2}, // 125K, 87.5%
        {20, 2, 13, 2}, // 250K, 87.5%
        {10, 2, 13, 2}, // 500K, 87.5%
        {5,  2, 13, 2}, // 1M,   87.5%
    };

// data 구간 샘플 포인트: 흔히 쓰는 값(CiA 601-3, SocketCAN 기본)으로. 예전에는 60 % 였다
static const can_baud_cfg_t can_baud_cfg_80m_data[] =
    {
        {40, 5, 14, 5}, // 100K, 75%
        {32, 5, 14, 5}, // 125K, 75%
        {16, 5, 14, 5}, // 250K, 75%
        {8,  5, 14, 5}, // 500K, 75%
        {4,  5, 14, 5}, // 1M,   75%
        {2,  5, 14, 5}, // 2M    75%
        {1,  6, 13, 6}, // 4M    70%
        {1,  5, 10, 5}, // 5M    68.75%
    };

static const can_baud_cfg_t *p_baud_normal = can_baud_cfg_80m_normal;
static const can_baud_cfg_t *p_baud_data   = can_baud_cfg_80m_data;


static const uint32_t dlc_len_tbl[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 12, 16, 20, 24, 32, 48, 64};

static const hal_fdcan_frame_format_t frame_tbl[] =
    {
        HAL_FDCAN_FRAME_FORMAT_CLASSIC_CAN,
        HAL_FDCAN_FRAME_FORMAT_FD_NO_BRS,
        HAL_FDCAN_FRAME_FORMAT_FD_BRS
    };

static const hal_fdcan_mode_t mode_tbl[] =
    {
        HAL_FDCAN_MODE_NORMAL,
        HAL_FDCAN_MODE_BUS_MONITORING,
        HAL_FDCAN_MODE_INTERNAL_LOOPBACK,
        HAL_FDCAN_MODE_EXTERNAL_LOOPBACK,   // 이 보드 확장
    };
// clang-format on


static can_tbl_t can_tbl[CAN_MAX_CH];

static volatile uint32_t err_int_cnt     = 0;
static CanFilterType_t   can_filter_type = CAN_ID_MASK;

// FDCAN 외부 시각(16 비트) 과 TIM2 (32 비트) 의 차이. TIM2 아래 16 비트 = 외부 시각 + ts_off (C5 는 0)
static uint16_t ts_off = 0;

// 프로토콜 오류 기록 (ISR 이 넣고 can 스레드가 꺼낸다)
static volatile can_err_rec_t err_ring[CAN_ERR_REC_MAX];
static volatile uint32_t      err_w       = 0;
static volatile uint32_t      err_r       = 0;
static volatile uint32_t      err_dropped = 0;
static uint32_t               err_tokens  = CAN_ERR_REC_MAX;
static uint32_t               err_tok_t   = 0;

// 송신 확인: 송신 FIFO 에 넣은 프레임 사본. TX 이벤트에는 데이터가 없어 MessageMarker(사본 번호)로 찾는다
static can_msg_t tx_pend[CAN_TX_PEND_MAX];
static uint8_t   tx_pend_seq = 0;
// 이미 센 취소 완료 버퍼 (TXBCF 는 그 버퍼에 다시 넣을 때까지 켜져 있어, 콜백마다 다시 넘어온다)
static volatile uint32_t tx_fail_seen = 0;




bool canInit(void)
{
  bool ret = true;

  uint8_t i;


  for (i = 0; i < CAN_MAX_CH; i++)
  {
    can_tbl[i].is_init      = true;
    can_tbl[i].is_open      = false;
    can_tbl[i].err_code     = CAN_ERR_NONE;
    can_tbl[i].state        = 0;
    can_tbl[i].recovery_cnt = 0;

    can_tbl[i].q_rx_full_cnt   = 0;
    can_tbl[i].q_tx_full_cnt   = 0;
    can_tbl[i].fifo_full_cnt   = 0;
    can_tbl[i].fifo_lost_cnt   = 0;
    can_tbl[i].auto_retransmit = false;
    can_tbl[i].auto_recovery   = true;

    qbufferCreateBySize(&can_tbl[i].q_msg, (uint8_t *)&can_tbl[i].can_msg[0], sizeof(can_msg_t), CAN_MSG_RX_BUF_MAX);
  }
  canTimeInit();

  // FDCAN 클럭(PSIK 80 MHz)을 처음부터 고른다. 열기 전에 묻는 쪽도 맞는 클럭을 보게
  if (canClockInit() != true)
  {
    ret = false;
  }


  logPrintf("[%s] canInit()\n", ret ? "OK" : "E_");
  logPrintf("     FDCAN2 TCAN3403, kernel %lu Hz\n", HAL_RCC_FDCAN_GetKernelClkFreq());

#if CLI_USE(HW_CAN)
  cliAdd("can", cliCmd);
#endif
  return ret;
}

bool canLock(void)
{
  bool ret = true;
  return ret;
}

bool canUnLock(void)
{
  return true;
}

bool canOpen(uint8_t ch, CanMode_t mode, CanFrame_t frame, CanBaud_t baud, CanBaud_t baud_data)
{
  bool                ret = true;
  hal_fdcan_handle_t *p_can;
  hal_fdcan_config_t  cfg;
  uint32_t            tdc_offset;


  if (ch >= CAN_MAX_CH) return false;
  if ((uint32_t)mode > CAN_LOOPBACK_EXT) return false;
  if ((uint32_t)frame > CAN_FD_BRS) return false;
  if ((uint32_t)baud > CAN_1M) return false; // nominal 은 1M 까지
  if ((uint32_t)baud_data > CAN_5M) return false;
  if (HAL_RCC_FDCAN_GetKernelClkFreq() != CAN_KERNEL_HZ) return false;


  p_can = &can_tbl[ch].hfdcan;

  switch (ch)
  {
    case _DEF_CAN1:
      cfg.frame_format        = frame_tbl[frame];
      cfg.mode                = mode_tbl[mode];
      cfg.auto_retransmission = can_tbl[ch].auto_retransmit ? HAL_FDCAN_AUTO_RETRANSMISSION_ENABLE
                                                            : HAL_FDCAN_AUTO_RETRANSMISSION_DISABLE;
      cfg.transmit_pause      = HAL_FDCAN_TRANSMIT_PAUSE_ENABLE;
      cfg.protocol_exception  = HAL_FDCAN_PROTOCOL_EXCEPTION_ENABLE;
      if (can_tbl[ch].use_timing)
      {
        can_timing_t *t                           = &can_tbl[ch].timing;
        cfg.nominal_bit_timing.nominal_prescaler  = t->n_brp;
        cfg.nominal_bit_timing.nominal_jump_width = t->n_sjw;
        cfg.nominal_bit_timing.nominal_time_seg1  = t->n_seg1;
        cfg.nominal_bit_timing.nominal_time_seg2  = t->n_seg2;
        cfg.data_bit_timing.data_prescaler        = t->d_brp;
        cfg.data_bit_timing.data_jump_width       = t->d_sjw;
        cfg.data_bit_timing.data_time_seg1        = t->d_seg1;
        cfg.data_bit_timing.data_time_seg2        = t->d_seg2;
      }
      else
      {
        cfg.nominal_bit_timing.nominal_prescaler  = p_baud_normal[baud].prescaler;
        cfg.nominal_bit_timing.nominal_jump_width = p_baud_normal[baud].sjw;
        cfg.nominal_bit_timing.nominal_time_seg1  = p_baud_normal[baud].tseg1;
        cfg.nominal_bit_timing.nominal_time_seg2  = p_baud_normal[baud].tseg2;
        cfg.data_bit_timing.data_prescaler        = p_baud_data[baud_data].prescaler;
        cfg.data_bit_timing.data_jump_width       = p_baud_data[baud_data].sjw;
        cfg.data_bit_timing.data_time_seg1        = p_baud_data[baud_data].tseg1;
        cfg.data_bit_timing.data_time_seg2        = p_baud_data[baud_data].tseg2;
      }
      cfg.std_filters_nbr    = 28;
      cfg.ext_filters_nbr    = 8;
      cfg.tx_fifo_queue_mode = HAL_FDCAN_TX_MODE_FIFO;

      can_tbl[ch].mode       = mode;
      can_tbl[ch].frame      = frame;
      can_tbl[ch].baud       = baud;
      can_tbl[ch].baud_data  = baud_data;
      can_tbl[ch].fifo_idx   = HAL_FDCAN_RX_FIFO_0;
      can_tbl[ch].enable_int = HAL_FDCAN_IT_RX_FIFO_0_NEW_MSG | HAL_FDCAN_IT_RX_FIFO_0_FULL | HAL_FDCAN_IT_RX_FIFO_0_MSG_LOST | HAL_FDCAN_IT_BUS_OFF | HAL_FDCAN_IT_ERROR_WARNING | HAL_FDCAN_IT_ERROR_PASSIVE | HAL_FDCAN_IT_ARB_PROTOCOL_ERROR | // 오류마다 기록 (8.3)
                               HAL_FDCAN_IT_DATA_PROTOCOL_ERROR | HAL_FDCAN_IT_TX_EVT_FIFO_NEW_DATA |                                                                                                                                              // 송신 확인 (8.4)
                               HAL_FDCAN_IT_TX_ABORT_COMPLETE;                                                                                                                                                                                     // 취소 · one-shot 실패

      can_tbl[ch].err_code      = CAN_ERR_NONE;
      can_tbl[ch].last_lec      = 0;
      can_tbl[ch].last_dlec     = 0;
      can_tbl[ch].err_total     = 0;
      can_tbl[ch].recovery_cnt  = 0;
      can_tbl[ch].state         = 0;
      can_tbl[ch].rx_cnt        = 0;
      can_tbl[ch].tx_cnt        = 0;
      can_tbl[ch].tx_ok_cnt     = 0;
      can_tbl[ch].tx_fail_cnt   = 0;
      tx_pend_seq               = 0;
      tx_fail_seen              = 0;
      can_tbl[ch].fifo_lost_cnt = 0;
      can_tbl[ch].q_rx_full_cnt = 0;
      can_tbl[ch].q_tx_full_cnt = 0;
      err_r                     = err_w;
      err_dropped               = 0;
      err_tokens                = CAN_ERR_REC_MAX;
      qbufferFlush(&can_tbl[ch].q_msg);
      ret = true;
      break;
  }

  if (ret != true)
  {
    return false;
  }

  // HAL2 는 초기화된 핸들을 다시 Init 하지 못한다 — 열려 있던 것은 먼저 내린다
  if (HAL_FDCAN_GetState(p_can) != HAL_FDCAN_STATE_RESET)
  {
    if (can_tbl[ch].is_open)
    {
      HAL_FDCAN_Stop(p_can);
    }
    HAL_FDCAN_DeInit(p_can);
    can_tbl[ch].is_open = false;
  }

  // 주변장치를 리셋해 오류 카운터(TEC · REC)를 0 으로. FDCAN 은 INIT 만으로는 카운터가 남아서,
  // PASSIVE 로 닫았다 다시 열어도 PASSIVE 였다 (버스 다시 열기로 복구가 안 됨).
  canMspInit(ch);

  if (HAL_FDCAN_Init(p_can, HAL_FDCAN2) != HAL_OK)
  {
    return false;
  }
  if (HAL_FDCAN_SetConfig(p_can, &cfg) != HAL_OK)
  {
    return false;
  }

  canSetFilterType(CAN_ID_MASK);
  canConfigFilter(ch, 0, CAN_STD, 0x0000, 0x0000);
  canConfigFilter(ch, 0, CAN_EXT, 0x0000, 0x0000);


  // 원격 프레임(RTR)은 받지 않는다 (PC 프로토콜에 RTR 이 없어 데이터 프레임으로 잘못 보였다)
  hal_fdcan_global_filter_config_t gf;

  gf.acceptance_non_matching_std = HAL_FDCAN_NO_MATCH_REJECT;
  gf.acceptance_non_matching_ext = HAL_FDCAN_NO_MATCH_REJECT;
  gf.acceptance_remote_std       = HAL_FDCAN_REMOTE_REJECT;
  gf.acceptance_remote_ext       = HAL_FDCAN_REMOTE_REJECT;
  if (HAL_FDCAN_SetGlobalFilter(p_can, &gf) != HAL_OK)
  {
    return false;
  }
  // 받은 프레임의 시작(SOF) 시각: FDCAN 이 외부 시각(TIM2, 1 MHz) 을 잡아 둔다 (canRxFifoCallback 에서 32 비트로)
  hal_fdcan_timestamp_config_t ts_cfg;

  ts_cfg.timestamp_source    = HAL_FDCAN_TIMESTAMP_SOURCE_EXTERNAL;
  ts_cfg.timestamp_prescaler = HAL_FDCAN_TIMESTAMP_PRESC_1;
  if (HAL_FDCAN_SetConfigTimestampCounter(p_can, &ts_cfg) != HAL_OK)
  {
    return false;
  }
  if (HAL_FDCAN_SetInterruptGroupsToLine(p_can,
                                         HAL_FDCAN_IT_GROUP_RX_FIFO_0 | HAL_FDCAN_IT_GROUP_RX_FIFO_1 | HAL_FDCAN_IT_GROUP_STATUS_MSG | HAL_FDCAN_IT_GROUP_TX_FIFO_ERROR | HAL_FDCAN_IT_GROUP_MISC | HAL_FDCAN_IT_GROUP_BIT_LINE_ERROR | HAL_FDCAN_IT_GROUP_PROTOCOL_ERROR,
                                         HAL_FDCAN_IT_LINE_0)
      != HAL_OK
      || HAL_FDCAN_EnableInterrupts(p_can, can_tbl[ch].enable_int) != HAL_OK || HAL_FDCAN_EnableTxBufferCancellationInterrupts(p_can, HAL_FDCAN_IT_TX_ABORT_BUFFER_ALL) != HAL_OK || HAL_FDCAN_EnableInterruptLines(p_can, HAL_FDCAN_IT_LINE_0) != HAL_OK)
  {
    return false;
  }


  // TDC 는 data 비트가 짧을 때(prescaler ≤ 2: 2M 이상)만. 낮은 속도에서는 offset 이 7 비트(127)를 넘는다.
  // 직접 정한 타이밍이면 그 TDC 방식대로 (0 끔, 1 자동, 2 직접)
  uint8_t tdc_mode   = can_tbl[ch].use_timing ? can_tbl[ch].timing.tdc_mode : 1;
  uint8_t tdc_filter = 0;
  if (tdc_mode == 2)
  {
    tdc_offset = can_tbl[ch].timing.tdc_offset;
    tdc_filter = can_tbl[ch].timing.tdc_filter;
  }
  else
  {
    tdc_offset = cfg.data_bit_timing.data_prescaler * cfg.data_bit_timing.data_time_seg1;
  }
  // 자동: data 비트레이트가 2M 이상일 때만 (비트가 짧아 송수신기 지연이 샘플 포인트를 넘을 수 있을 때).
  // 예전에는 prescaler ≤ 2 로 봤는데, 직접 정한 타이밍은 낮은 속도도 prescaler 가 작을 수 있다
  uint32_t data_tq  = 1 + cfg.data_bit_timing.data_time_seg1 + cfg.data_bit_timing.data_time_seg2;
  uint32_t data_bps = HAL_RCC_FDCAN_GetKernelClkFreq() / (cfg.data_bit_timing.data_prescaler * data_tq);
  if (tdc_mode == 2 || (tdc_mode == 1 && data_bps >= 2000000 && tdc_offset <= 127))
  {
    hal_fdcan_tx_delay_comp_config_t tdc;

    tdc.tx_delay_comp_offset     = tdc_offset;
    tdc.tx_delay_comp_win_length = tdc_filter;
    if (HAL_FDCAN_SetConfigTxDelayCompensation(p_can, &tdc) != HAL_OK) return false;
    if (HAL_FDCAN_EnableTxDelayCompensation(p_can) != HAL_OK) return false;
  }

  if (HAL_FDCAN_Start(p_can) != HAL_OK)
  {
    return false;
  }


  can_tbl[ch].is_open = true;


  return ret;
}

bool canIsOpen(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return false;

  return can_tbl[ch].is_open;
}

void canClose(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return;

  // 컨트롤러를 버스에서 뺀다 (ACK 도 안 함). 받아 둔 프레임은 버린다 (다시 열 때 지난 것이 오지 않게).
  if (can_tbl[ch].is_open)
  {
    HAL_FDCAN_Stop(&can_tbl[ch].hfdcan);
    HAL_FDCAN_DeInit(&can_tbl[ch].hfdcan);
    canMspDeInit(ch);
  }
  can_tbl[ch].is_open  = false;
  can_tbl[ch].err_code = CAN_ERR_NONE;
  qbufferFlush(&can_tbl[ch].q_msg);
  return;
}

bool canGetInfo(uint8_t ch, can_info_t *p_info)
{
  if (ch >= CAN_MAX_CH) return false;

  p_info->baud      = can_tbl[ch].baud;
  p_info->baud_data = can_tbl[ch].baud_data;
  p_info->frame     = can_tbl[ch].frame;
  p_info->mode      = can_tbl[ch].mode;

  return true;
}

CanDlc_t canGetDlc(uint8_t length)
{
  CanDlc_t ret;

  if (length >= 64)
    ret = CAN_DLC_64;
  else if (length >= 48)
    ret = CAN_DLC_48;
  else if (length >= 32)
    ret = CAN_DLC_32;
  else if (length >= 24)
    ret = CAN_DLC_24;
  else if (length >= 20)
    ret = CAN_DLC_20;
  else if (length >= 16)
    ret = CAN_DLC_16;
  else if (length >= 12)
    ret = CAN_DLC_12;
  else if (length >= 8)
    ret = CAN_DLC_8;
  else
    ret = (CanDlc_t)length;

  return ret;
}

uint8_t canGetLen(CanDlc_t dlc)
{
  return dlc_len_tbl[(int)dlc];
}

bool canSetFilterType(CanFilterType_t filter_type)
{
  can_filter_type = filter_type;
  return true;
}

bool canGetFilterType(CanFilterType_t *p_filter_type)
{
  *p_filter_type = can_filter_type;
  return true;
}

bool canConfigFilter(uint8_t ch, uint8_t index, CanIdType_t id_type, uint32_t id, uint32_t id_mask)
{
  bool               ret = false;
  hal_fdcan_filter_t sFilterConfig;


  if (ch >= CAN_MAX_CH) return false;


  if (id_type == CAN_STD)
  {
    sFilterConfig.id_type = HAL_FDCAN_ID_STANDARD;
  }
  else
  {
    sFilterConfig.id_type = HAL_FDCAN_ID_EXTENDED;
  }

  if (can_tbl[ch].fifo_idx == HAL_FDCAN_RX_FIFO_0)
  {
    sFilterConfig.filter_config = HAL_FDCAN_FILTER_TO_RX_FIFO_0;
  }
  else
  {
    sFilterConfig.filter_config = HAL_FDCAN_FILTER_TO_RX_FIFO_1;
  }

  sFilterConfig.filter_index = index;
  if (can_filter_type == CAN_ID_MASK)
    sFilterConfig.filter_type = HAL_FDCAN_FILTER_TYPE_CLASSIC;
  else
    sFilterConfig.filter_type = HAL_FDCAN_FILTER_TYPE_RANGE;
  // 범위를 넘는 비트가 필터 설정 비트(SFT · SFEC)로 새지 않게
  uint32_t id_bits         = (id_type == CAN_STD) ? 0x7FF : 0x1FFFFFFF;
  sFilterConfig.filter_id1 = id & id_bits;
  sFilterConfig.filter_id2 = id_mask & id_bits;

  if (HAL_FDCAN_SetFilter(&can_tbl[ch].hfdcan, &sFilterConfig) == HAL_OK)
  {
    ret = true;
  }

  return ret;
}

uint32_t canMsgAvailable(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return 0;

  return qbufferAvailable(&can_tbl[ch].q_msg);
}

bool canMsgInit(can_msg_t *p_msg, CanFrame_t frame, CanIdType_t id_type, CanDlc_t dlc)
{
  if ((uint32_t)dlc > CAN_DLC_64) return false;
  p_msg->frame   = frame;
  p_msg->id_type = id_type;
  p_msg->dlc     = dlc;
  p_msg->length  = dlc_len_tbl[dlc];
  p_msg->tx_tag  = 0;
  return true;
}

bool canMsgWrite(uint8_t ch, can_msg_t *p_msg, uint32_t timeout)
{
  hal_fdcan_handle_t   *p_can;
  hal_fdcan_tx_header_t tx_header;
  uint32_t              pre_time;
  bool                  ret = true;


  if (ch >= CAN_MAX_CH) return false;

  if (can_tbl[ch].is_open != true) return false;
  // PASSIVE 에서도 보낸다 (CAN 규격상 보낼 수 있고, 막으면 TEC 가 내려올 길이 없다). BUS-OFF 에서만 버린다.
  if (can_tbl[ch].err_code & CAN_ERR_BUS_OFF)
  {
    can_tbl[ch].q_tx_full_cnt++;
    return false;
  }

  // 값 확인: 틀리면 보내지 않는다 (표 밖을 읽거나 헤더 필드가 정해지지 않은 채 나가던 것)
  if ((uint32_t)p_msg->frame > CAN_FD_BRS) return false;
  if ((uint32_t)p_msg->id_type > CAN_EXT) return false;
  if ((uint32_t)p_msg->dlc > CAN_DLC_64) return false;
  if (p_msg->frame == CAN_CLASSIC && p_msg->dlc > CAN_DLC_8) return false;


  p_can = &can_tbl[ch].hfdcan;

  tx_header.d64 = 0;

  switch (p_msg->id_type)
  {
    case CAN_STD:
      tx_header.b.identifier_type = HAL_FDCAN_ID_STANDARD;
      break;

    case CAN_EXT:
      tx_header.b.identifier_type = HAL_FDCAN_ID_EXTENDED;
      break;
  }

  switch (p_msg->frame)
  {
    case CAN_CLASSIC:
      tx_header.b.frame_format    = HAL_FDCAN_HEADER_FRAME_FORMAT_CAN;
      tx_header.b.bit_rate_switch = HAL_FDCAN_BIT_RATE_SWITCH_OFF;
      break;

    case CAN_FD_NO_BRS:
      tx_header.b.frame_format    = HAL_FDCAN_HEADER_FRAME_FORMAT_FD_CAN;
      tx_header.b.bit_rate_switch = HAL_FDCAN_BIT_RATE_SWITCH_OFF;
      break;

    case CAN_FD_BRS:
      tx_header.b.frame_format    = HAL_FDCAN_HEADER_FRAME_FORMAT_FD_CAN;
      tx_header.b.bit_rate_switch = HAL_FDCAN_BIT_RATE_SWITCH_ON;
      break;
  }

  // 범위를 넘는 비트가 RTR · XTD · ESI 비트로 새지 않게
  tx_header.b.identifier            = p_msg->id & ((p_msg->id_type == CAN_STD) ? 0x7FF : 0x1FFFFFFF);
  tx_header.b.message_marker        = 0;
  tx_header.b.event_fifo_control    = HAL_FDCAN_TX_EVENTS_FIFO_DISCARD;
  tx_header.b.error_state_indicator = HAL_FDCAN_ERROR_STATE_IND_ACTIVE;
  tx_header.b.frame_type            = HAL_FDCAN_FRAME_DATA;
  tx_header.b.data_length           = (hal_fdcan_data_length_code_t)p_msg->dlc;


  // 송신 FIFO 에 자리가 날 때까지 잠깐 기다렸다가 넣는다 (예전에는 넣은 뒤에 기다려 몰아 보내면 버렸다)
  pre_time = millis();
  while (HAL_FDCAN_GetTxFifoFreeLevel(p_can) == HAL_FDCAN_TX_FIFO_FREE_LEVEL_0)
  {
    if (millis() - pre_time >= timeout)
    {
      can_tbl[ch].q_tx_full_cnt++;
      return false;
    }
  }

  // 송신 확인: 사본을 두고 그 번호를 MessageMarker 로. 나가면 TX 이벤트로 시각과 함께 돌아온다
  if (can_tbl[ch].tx_confirm)
  {
    uint8_t idx  = tx_pend_seq++ % CAN_TX_PEND_MAX;
    tx_pend[idx] = *p_msg;
    if (tx_pend[idx].tx_tag == 0) tx_pend[idx].tx_tag = 1;
    tx_header.b.message_marker     = idx;
    tx_header.b.event_fifo_control = HAL_FDCAN_TX_EVENTS_FIFO_STORE;
  }

  if (HAL_FDCAN_ReqTransmitMsgFromFIFOQ(p_can, &tx_header, p_msg->data) == HAL_OK)
  {
    // 이 버퍼는 새로 넣었으니 다음 취소는 다시 센다
    __disable_irq();
    tx_fail_seen &= ~HAL_FDCAN_GetLatestTxFifoQRequestBuffer(p_can);
    __enable_irq();
    can_tbl[ch].tx_cnt++;
  }
  else
  {
    ret = false;
  }

  return ret;
}

bool canMsgRead(uint8_t ch, can_msg_t *p_msg)
{
  bool ret = true;


  if (ch >= CAN_MAX_CH) return 0;

  ret = qbufferRead(&can_tbl[ch].q_msg, (uint8_t *)p_msg, 1);

  return ret;
}

uint16_t canGetRxErrCount(uint8_t ch)
{
  uint16_t                   ret = 0;
  hal_fdcan_error_counters_t error_counters;

  if (ch >= CAN_MAX_CH) return 0;

  if (HAL_FDCAN_GetErrorCounters(&can_tbl[ch].hfdcan, &error_counters) == HAL_OK)
  {
    ret = error_counters.rx_error_cnt;
  }

  return ret;
}

uint16_t canGetTxErrCount(uint8_t ch)
{
  uint16_t                   ret = 0;
  hal_fdcan_error_counters_t error_counters;

  if (ch >= CAN_MAX_CH) return 0;

  if (HAL_FDCAN_GetErrorCounters(&can_tbl[ch].hfdcan, &error_counters) == HAL_OK)
  {
    ret = error_counters.tx_error_cnt;
  }

  return ret;
}

uint32_t canGetError(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return 0;

  return can_tbl[ch].err_code;
}

uint32_t canGetRxCount(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return 0;

  return can_tbl[ch].rx_cnt;
}

uint32_t canGetTxCount(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return 0;

  return can_tbl[ch].tx_cnt;
}

uint32_t canGetState(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return 0;

  return HAL_FDCAN_GetState(&can_tbl[ch].hfdcan);
}

void canAttachRxInterrupt(uint8_t ch, bool (*handler)(uint8_t ch, CanEvent_t evt, can_msg_t *arg))
{
  if (ch >= CAN_MAX_CH) return;

  can_tbl[ch].handler = handler;
}

void canDetachRxInterrupt(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return;

  can_tbl[ch].handler = NULL;
}

// 아직 나가지 못한 송신 대기 프레임을 모두 취소한다. 자동 재전송이면 ACK 가 없을 때 하드웨어가 끝없이 다시 보내므로
// 주기 송신을 멈출 때 부른다
void canTxAbort(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return;
  if (can_tbl[ch].is_open != true) return;

  HAL_FDCAN_ReqAbortOfTxBuffer(&can_tbl[ch].hfdcan, HAL_FDCAN_TX_BUFFER_0 | HAL_FDCAN_TX_BUFFER_1 | HAL_FDCAN_TX_BUFFER_2);
}

// 송신 확인 켜기 (열기 전에). 켜면 실제로 나간 프레임이 그 시각(SOF)으로 받은 큐에 들어온다 (tx_tag 가 0 이 아님)
void canSetTxConfirm(uint8_t ch, bool enable)
{
  if (ch >= CAN_MAX_CH) return;

  can_tbl[ch].tx_confirm = enable;
}

// 직접 정한 비트 타이밍 (다음에 열 때 쓴다). NULL 이면 표로 돌아간다. 범위를 넘으면 false (FDCAN 범위, 규격 8.5)
bool canSetTiming(uint8_t ch, const can_timing_t *p_timing)
{
  if (ch >= CAN_MAX_CH) return false;

  if (p_timing == NULL)
  {
    can_tbl[ch].use_timing = false;
    return true;
  }
  const can_timing_t *t  = p_timing;
  bool                ok = t->n_brp >= 1 && t->n_brp <= 512 && t->n_seg1 >= 2 && t->n_seg1 <= 256 && t->n_seg2 >= 2 && t->n_seg2 <= 128 && t->n_sjw >= 1 && t->n_sjw <= t->n_seg2 && t->d_brp >= 1 && t->d_brp <= 32 && t->d_seg1 >= 1 && t->d_seg1 <= 32 && t->d_seg2 >= 1 && t->d_seg2 <= 16 && t->d_sjw >= 1 && t->d_sjw <= t->d_seg2 && t->tdc_mode <= 2 && t->tdc_offset <= 127 && t->tdc_filter <= 127;
  if (ok != true) return false;

  can_tbl[ch].timing     = *t;
  can_tbl[ch].use_timing = true;
  return true;
}

// 지금 들어간 비트 타이밍 (레지스터에서 읽는다). 열려 있어야 한다
bool canGetTiming(uint8_t ch, can_timing_t *p_timing)
{
  if (ch >= CAN_MAX_CH) return false;
  if (can_tbl[ch].is_open != true) return false;

  FDCAN_GlobalTypeDef *r    = (FDCAN_GlobalTypeDef *)((uint32_t)can_tbl[ch].hfdcan.instance);
  uint32_t             nbtp = r->NBTP;
  uint32_t             dbtp = r->DBTP;
  uint32_t             tdcr = r->TDCR;

  p_timing->n_sjw  = (uint8_t)(((nbtp >> 25) & 0x7F) + 1);
  p_timing->n_brp  = (uint16_t)(((nbtp >> 16) & 0x1FF) + 1);
  p_timing->n_seg1 = (uint16_t)(((nbtp >> 8) & 0xFF) + 1);
  p_timing->n_seg2 = (uint8_t)((nbtp & 0x7F) + 1);
  p_timing->d_brp  = (uint8_t)(((dbtp >> 16) & 0x1F) + 1);
  p_timing->d_seg1 = (uint8_t)(((dbtp >> 8) & 0x1F) + 1);
  p_timing->d_seg2 = (uint8_t)(((dbtp >> 4) & 0x0F) + 1);
  p_timing->d_sjw  = (uint8_t)((dbtp & 0x0F) + 1);
  // TDC 가 켜져 있으면 "직접" 으로 알린다 (자동이어도 실제로 넣은 offset 을 보이려고)
  p_timing->tdc_mode   = (dbtp & FDCAN_DBTP_TDC) ? 2 : 0;
  p_timing->tdc_offset = (uint8_t)((tdcr >> 8) & 0x7F);
  p_timing->tdc_filter = (uint8_t)(tdcr & 0x7F);
  return true;
}

bool canUpdate(void)
{
  enum
  {
    CAN_STATE_IDLE,
    CAN_STATE_WAIT
  };
  bool       ret = false;
  can_tbl_t *p_can;


  for (int i = 0; i < CAN_MAX_CH; i++)
  {
    p_can = &can_tbl[i];


    switch (p_can->state)
    {
      case CAN_STATE_IDLE:
        // 수동 복구면 그대로 둔다 (PC 가 버스를 다시 열어 복구)
        if ((p_can->err_code & CAN_ERR_BUS_OFF) && p_can->auto_recovery)
        {
          canRecovery(i);
          p_can->state = CAN_STATE_WAIT;
          ret          = true;
        }
        break;

      case CAN_STATE_WAIT:
        if ((p_can->err_code & CAN_ERR_BUS_OFF) == 0)
        {
          p_can->state = CAN_STATE_IDLE;
        }
        break;
    }
  }

  return ret;
}

bool canSetOption(uint8_t ch, bool auto_retransmit, bool auto_recovery)
{
  if (ch >= CAN_MAX_CH) return false;

  can_tbl[ch].auto_retransmit = auto_retransmit;
  can_tbl[ch].auto_recovery   = auto_recovery;
  return true;
}

uint32_t canMicros(void)
{
  return TIM2->CNT;
}

bool canErrRecPeek(uint8_t ch, can_err_rec_t *p_rec)
{
  (void)ch;
  if (err_r == err_w) return false;
  volatile can_err_rec_t *r = &err_ring[err_r % CAN_ERR_REC_MAX];
  p_rec->t_us               = r->t_us;
  p_rec->lec                = r->lec;
  p_rec->phase              = r->phase;
  p_rec->tec                = r->tec;
  p_rec->rec                = r->rec;
  return true;
}

bool canErrRecRead(uint8_t ch, can_err_rec_t *p_rec)
{
  if (canErrRecPeek(ch, p_rec) != true) return false;
  err_r++;
  return true;
}

uint32_t canErrRecDropped(uint8_t ch)
{
  (void)ch;
  return err_dropped;
}

bool canGetCounters(uint8_t ch, can_counters_t *p_cnt)
{
  if (ch >= CAN_MAX_CH) return false;

  p_cnt->rx         = can_tbl[ch].rx_cnt;
  p_cnt->tx         = can_tbl[ch].tx_confirm ? can_tbl[ch].tx_ok_cnt : can_tbl[ch].tx_cnt;
  p_cnt->lost_hw    = can_tbl[ch].fifo_lost_cnt;
  p_cnt->lost_queue = can_tbl[ch].q_rx_full_cnt;
  p_cnt->tx_drop    = can_tbl[ch].q_tx_full_cnt + can_tbl[ch].tx_fail_cnt;
  return true;
}

bool canGetBusStatus(uint8_t ch, can_bus_status_t *p_status)
{
  hal_fdcan_protocol_status_t ps;
  hal_fdcan_error_counters_t  ec;
  can_tbl_t                  *p_can;


  if (ch >= CAN_MAX_CH) return false;
  p_can = &can_tbl[ch];
  if (p_can->is_open != true) return false;

  if (HAL_FDCAN_GetProtocolStatus(&p_can->hfdcan, &ps) != HAL_OK) return false;
  if (HAL_FDCAN_GetErrorCounters(&p_can->hfdcan, &ec) != HAL_OK) return false;

  // LEC 7 = 지난번 읽은 뒤로 바뀌지 않음. 0 은 오류 없이 주고받았음 — 마지막 오류 종류는 그대로 둔다.
  if (ps.last_error_code >= 1 && ps.last_error_code <= 6)
  {
    p_can->last_lec = (uint8_t)ps.last_error_code;
    p_can->err_total++;
  }
  if (ps.data_last_error_code >= 1 && ps.data_last_error_code <= 6)
  {
    p_can->last_dlec = (uint8_t)ps.data_last_error_code;
    p_can->err_total++;
  }

  if (ps.bus_off == HAL_FDCAN_BUS_OFF_FLAG_SET)
    p_status->state = CAN_BUS_OFF;
  else if (ps.error_status == HAL_FDCAN_ERROR_PASSIVE)
    p_status->state = CAN_BUS_PASSIVE;
  else if (ps.error_warning == HAL_FDCAN_WARNING_ERROR_ANY_COUNTER_OVER_LIMIT)
    p_status->state = CAN_BUS_WARNING;
  else
    p_status->state = CAN_BUS_ACTIVE;

  p_status->lec     = p_can->last_lec;
  p_status->dlec    = p_can->last_dlec;
  p_status->tec     = (uint16_t)ec.tx_error_cnt;
  p_status->rec     = (uint16_t)(ec.rx_error_passive_status == HAL_FDCAN_RX_ERROR_PASSIVE_REACH_LEVEL ? 128 : ec.rx_error_cnt);
  p_status->bus_off = p_can->recovery_cnt;
  p_status->errors  = p_can->err_total;
  return true;
}

void canErrClear(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return;

  can_tbl[ch].err_code = CAN_ERR_NONE;
}

void canErrPrint(uint8_t ch)
{
  uint32_t err_code;


  if (ch >= CAN_MAX_CH) return;

  err_code = can_tbl[ch].err_code;

  if (err_code & CAN_ERR_PASSIVE) logPrintf("  ERR : CAN_ERR_PASSIVE\n");
  if (err_code & CAN_ERR_WARNING) logPrintf("  ERR : CAN_ERR_WARNING\n");
  if (err_code & CAN_ERR_BUS_OFF) logPrintf("  ERR : CAN_ERR_BUS_OFF\n");
}

void FDCAN2_IT0_IRQHandler(void)
{
  HAL_FDCAN_IRQHandler(&can_tbl[_DEF_CAN1].hfdcan);
}

// HAL2 는 프로토콜 오류(PEA · PED)와 상태 변화(EP · EW · BO)를 모두 여기로 보낸다 (G4 는 ErrorStatusCallback 이 따로)
void HAL_FDCAN_ErrorCallback(hal_fdcan_handle_t *hfdcan)
{
  uint8_t        ch     = _DEF_CAN1;
  uint32_t       e      = hfdcan->last_error_codes;
  const uint32_t status = HAL_FDCAN_ERROR_BUS_FAULT_OFF | HAL_FDCAN_ERROR_BUS_FAULT_PASSIVE | HAL_FDCAN_ERROR_BUS_FAULT_WARNING;
  const uint32_t proto  = HAL_FDCAN_ERROR_PROTOCOL_ARBT | HAL_FDCAN_ERROR_PROTOCOL_DATA;

  err_int_cnt++;

  // HAL 은 last_error_codes 에 쌓기만 하고 지우지 않는다
  hfdcan->last_error_codes = HAL_FDCAN_ERROR_NONE;

  if (e & status) canErrUpdate(ch);
  if (e & HAL_FDCAN_ERROR_PROTOCOL_ARBT) canErrRecord(ch, 0);
  if (e & HAL_FDCAN_ERROR_PROTOCOL_DATA) canErrRecord(ch, 1);
  if (e & ~(status | proto))
  {
    can_tbl[ch].err_code |= CAN_ERR_ETC;
  }
}

void HAL_FDCAN_RxFifo0Callback(hal_fdcan_handle_t *hfdcan, uint32_t rx_fifo0_interrupts)
{
  if ((rx_fifo0_interrupts & HAL_FDCAN_IT_RX_FIFO_0_NEW_MSG) != 0)
  {
    canRxFifoCallback(_DEF_CAN1, hfdcan);
  }

  if ((rx_fifo0_interrupts & HAL_FDCAN_IT_RX_FIFO_0_FULL) != 0)
  {
    can_tbl[_DEF_CAN1].fifo_full_cnt++;
  }

  if ((rx_fifo0_interrupts & HAL_FDCAN_IT_RX_FIFO_0_MSG_LOST) != 0)
  {
    can_tbl[_DEF_CAN1].fifo_lost_cnt++;
  }
}

// 송신 확인: 나간 프레임(TX 이벤트)을 사본에서 찾아 나간 시각으로 받은 큐에 넣는다
void HAL_FDCAN_TxEventFifoCallback(hal_fdcan_handle_t *hfdcan, uint32_t tx_event_fifo_interrupts)
{
  can_tbl_t                     *p_can = &can_tbl[_DEF_CAN1];
  FDCAN_GlobalTypeDef           *r     = (FDCAN_GlobalTypeDef *)((uint32_t)hfdcan->instance);
  hal_fdcan_tx_evt_fifo_header_t ev;

  (void)tx_event_fifo_interrupts;

  // 비었을 때 HAL_FDCAN_GetTxEvent 를 부르면 오류로 돌아오므로 채움 수준을 먼저 본다
  while ((r->TXEFS & FDCAN_TXEFS_EFFL) != 0U)
  {
    if (HAL_FDCAN_GetTxEvent(hfdcan, &ev) != HAL_OK) break;

    can_msg_t *p_msg = (can_msg_t *)qbufferPeekWrite(&p_can->q_msg);

    *p_msg         = tx_pend[ev.b.message_marker % CAN_TX_PEND_MAX];
    p_msg->time_us = canTs32((uint16_t)ev.b.tx_timestamp);
    p_can->tx_ok_cnt++;
    if (qbufferWrite(&p_can->q_msg, NULL, 1) != true)
    {
      p_can->q_rx_full_cnt++;
    }
  }
}

// 취소가 끝났거나 one-shot 이 실패한 송신 버퍼 (나가지 못함)
void HAL_FDCAN_TxBufferAbortCallback(hal_fdcan_handle_t *hfdcan, uint32_t tx_buffers_idx)
{
  (void)hfdcan;

  uint32_t fresh = tx_buffers_idx & ~tx_fail_seen;

  tx_fail_seen                   |= tx_buffers_idx;
  can_tbl[_DEF_CAN1].tx_fail_cnt += (uint32_t)__builtin_popcount(fresh);
}




void canRecovery(uint8_t ch)
{
  if (ch >= CAN_MAX_CH) return;
  if (can_tbl[ch].is_open != true) return;

  can_tbl[ch].err_code = CAN_ERR_NONE;

  HAL_FDCAN_Stop(&can_tbl[ch].hfdcan);
  HAL_FDCAN_Start(&can_tbl[ch].hfdcan);

  can_tbl[ch].recovery_cnt++;
}

void canRxFifoCallback(uint8_t ch, hal_fdcan_handle_t *hfdcan)
{
  can_msg_t            *rx_buf;
  hal_fdcan_rx_header_t rx_header;


  rx_buf = (can_msg_t *)qbufferPeekWrite(&can_tbl[ch].q_msg);

  if (HAL_FDCAN_GetReceivedMessage(hfdcan, HAL_FDCAN_RX_FIFO_0, &rx_header, rx_buf->data) == HAL_OK)
  {
    if (rx_header.b.identifier_type == HAL_FDCAN_ID_STANDARD)
    {
      rx_buf->id      = rx_header.b.identifier;
      rx_buf->id_type = CAN_STD;
    }
    else
    {
      rx_buf->id      = rx_header.b.identifier;
      rx_buf->id_type = CAN_EXT;
    }
    rx_buf->time_us = canTs32((uint16_t)rx_header.b.rx_timestamp);
    rx_buf->tx_tag  = 0;

    rx_buf->length = dlc_len_tbl[rx_header.b.data_length & 0x0F];
    rx_buf->dlc    = canGetDlc(rx_buf->length);

    if (rx_header.b.frame_format == HAL_FDCAN_HEADER_FRAME_FORMAT_FD_CAN)
    {
      if (rx_header.b.bit_rate_switch == HAL_FDCAN_BIT_RATE_SWITCH_ON)
      {
        rx_buf->frame = CAN_FD_BRS;
      }
      else
      {
        rx_buf->frame = CAN_FD_NO_BRS;
      }
    }
    else
    {
      rx_buf->frame = CAN_CLASSIC;
    }

    can_tbl[ch].rx_cnt++;

    if (qbufferWrite(&can_tbl[ch].q_msg, NULL, 1) != true)
    {
      can_tbl[ch].q_rx_full_cnt++;
    }

    if (can_tbl[ch].handler != NULL)
    {
      if ((*can_tbl[ch].handler)(ch, CAN_EVT_MSG, (void *)rx_buf) == true)
      {
        qbufferRead(&can_tbl[ch].q_msg, NULL, 1);
      }
    }
  }
}

void canInfoPrint(uint8_t ch)
{
  can_tbl_t *p_can = &can_tbl[ch];

#ifdef _USE_HW_CLI
#define canPrintf cliPrintf
#else
#define canPrintf logPrintf
#endif

  canPrintf("ch            : ");
  switch (ch)
  {
    case _DEF_CAN1:
      canPrintf("_DEF_CAN1\n");
      break;
    case _DEF_CAN2:
      canPrintf("_DEF_CAN2\n");
      break;
  }

  canPrintf("is_open       : ");
  if (p_can->is_open)
    canPrintf("true\n");
  else
    canPrintf("false\n");

  canPrintf("baud          : ");
  switch (p_can->baud)
  {
    case CAN_100K:
      canPrintf("100K\n");
      break;
    case CAN_125K:
      canPrintf("125K\n");
      break;
    case CAN_250K:
      canPrintf("250K\n");
      break;
    case CAN_500K:
      canPrintf("500K\n");
      break;
    case CAN_1M:
      canPrintf("1M\n");
      break;
    default:
      break;
  }

  canPrintf("baud data     : ");
  switch (p_can->baud_data)
  {
    case CAN_100K:
      canPrintf("100K\n");
      break;
    case CAN_125K:
      canPrintf("125K\n");
      break;
    case CAN_250K:
      canPrintf("250K\n");
      break;
    case CAN_500K:
      canPrintf("500K\n");
      break;
    case CAN_1M:
      canPrintf("1M\n");
      break;

    case CAN_2M:
      canPrintf("2M\n");
      break;
    case CAN_4M:
      canPrintf("4M\n");
      break;
    case CAN_5M:
      canPrintf("5M\n");
      break;
  }

  canPrintf("mode          : ");
  switch (p_can->mode)
  {
    case CAN_NORMAL:
      canPrintf("NORMAL\n");
      break;
    case CAN_MONITOR:
      canPrintf("MONITOR\n");
      break;
    case CAN_LOOPBACK:
      canPrintf("LOOPBACK\n");
      break;
    case CAN_LOOPBACK_EXT:
      canPrintf("LOOPBACK_EXT\n");
      break;
  }

  canPrintf("frame         : ");
  switch (p_can->frame)
  {
    case CAN_CLASSIC:
      canPrintf("CAN_CLASSIC\n");
      break;
    case CAN_FD_NO_BRS:
      canPrintf("CAN_FD_NO_BRS\n");
      break;
    case CAN_FD_BRS:
      canPrintf("CAN_FD_BRS\n");
      break;
  }
}

void canErrUpdate(uint8_t ch)
{
  hal_fdcan_protocol_status_t protocol_status;
  CanEvent_t                  can_evt = CAN_EVT_NONE;


  HAL_FDCAN_GetProtocolStatus(&can_tbl[ch].hfdcan, &protocol_status);

  if (protocol_status.error_status == HAL_FDCAN_ERROR_PASSIVE)
  {
    can_tbl[ch].err_code |= CAN_ERR_PASSIVE;
    can_evt               = CAN_EVT_ERR_PASSIVE;
  }
  else
  {
    can_tbl[ch].err_code &= ~CAN_ERR_PASSIVE;
  }

  if (protocol_status.error_warning == HAL_FDCAN_WARNING_ERROR_ANY_COUNTER_OVER_LIMIT)
  {
    can_tbl[ch].err_code |= CAN_ERR_WARNING;
    can_evt               = CAN_EVT_ERR_WARNING;
  }
  else
  {
    can_tbl[ch].err_code &= ~CAN_ERR_WARNING;
  }

  if (protocol_status.bus_off == HAL_FDCAN_BUS_OFF_FLAG_SET)
  {
    can_tbl[ch].err_code |= CAN_ERR_BUS_OFF;
    can_evt               = CAN_EVT_ERR_BUS_OFF;
  }
  else
  {
    can_tbl[ch].err_code &= ~CAN_ERR_BUS_OFF;
  }

  if (can_tbl[ch].handler != NULL)
  {
    if (can_evt != CAN_EVT_NONE)
    {
      (*can_tbl[ch].handler)(ch, can_evt, NULL);
    }
  }
}

// C5 의 FDCAN 외부 시각은 TIM2 아래 16 비트다 (G4 는 TIM3 — 32 에서 TSCV 와 TIM2 를 견줘 확인).
// TIM2 (32 비트, 1 MHz) 는 bsp 의 micros 가 이미 돌리고 있으므로 여기서는 차이 0 만 둔다
void canTimeInit(void)
{
  ts_off = 0;
}

// 16 비트 FDCAN 시각(TIM2 아래 16 비트) → TIM2 축 32 비트: 지금보다 늦을 수 없으니 넘으면 한 바퀴(65.5 ms) 앞
uint32_t canTs32(uint16_t ts)
{
  uint32_t now = TIM2->CNT;
  uint32_t t   = (now & 0xFFFF0000U) | (uint16_t)(ts + ts_off);

  if (t > now) t -= 0x10000U;
  return t;
}

// ISR: 오류 하나를 기록한다 (종류는 PSR 의 LEC/DLEC, TEC · REC). 한도를 넘거나 꽉 차면 세기만
void canErrRecord(uint8_t ch, uint8_t phase)
{
  hal_fdcan_protocol_status_t ps;
  hal_fdcan_error_counters_t  ec;
  can_tbl_t                  *p_can = &can_tbl[ch];
  uint32_t                    now   = TIM2->CNT;

  // 1 ms 마다 1 개씩 채워지는 바구니 (최대 CAN_ERR_REC_MAX)
  uint32_t add = (now - err_tok_t) / 1000U;
  if (add > 0)
  {
    err_tok_t  += add * 1000U;
    err_tokens  = (err_tokens + add > CAN_ERR_REC_MAX) ? CAN_ERR_REC_MAX : err_tokens + add;
  }

  HAL_FDCAN_GetProtocolStatus(&p_can->hfdcan, &ps);
  HAL_FDCAN_GetErrorCounters(&p_can->hfdcan, &ec);

  // PSR 을 읽으면 LEC 가 지워지므로 버스 상태(canGetBusStatus) 의 마지막 오류 · 오류 수도 여기서 고친다
  uint32_t code = phase ? ps.data_last_error_code : ps.last_error_code;
  if (code >= 1 && code <= 6)
  {
    if (phase)
      p_can->last_dlec = (uint8_t)code;
    else
      p_can->last_lec = (uint8_t)code;
    p_can->err_total++;
  }
  else
  {
    // 메인 루프의 canGetBusStatus 가 인터럽트보다 먼저 PSR 을 읽어 지웠으면 거기서 남긴 값을 쓴다
    code = phase ? p_can->last_dlec : p_can->last_lec;
  }

  if (err_tokens == 0 || err_w - err_r >= CAN_ERR_REC_MAX)
  {
    err_dropped++;
    return;
  }
  err_tokens--;

  volatile can_err_rec_t *r = &err_ring[err_w % CAN_ERR_REC_MAX];
  r->t_us                   = now;
  r->lec                    = (uint8_t)code;
  r->phase                  = phase;
  r->tec                    = (uint8_t)(ec.tx_error_cnt > 255 ? 255 : ec.tx_error_cnt);
  r->rec                    = (uint8_t)(ec.rx_error_passive_status == HAL_FDCAN_RX_ERROR_PASSIVE_REACH_LEVEL ? 128 : ec.rx_error_cnt);
  err_w++;
}

// FDCAN 커널 클럭: PSI 160 MHz (HSE 48 MHz 기준) → PSIK ÷2 = 80 MHz (G4 와 같다)
bool canClockInit(void)
{
  if (bspGetClock()->hse_ok != true)
  {
    return false;
  }
  if (HAL_RCC_PSIK_IsReady() == HAL_RCC_OSC_NOT_READY)
  {
    hal_rcc_psi_config_t psi;

    psi.psi_source = HAL_RCC_PSI_SRC_HSE;
    psi.psi_ref    = HAL_RCC_PSI_REF_48MHZ;
    psi.psi_out    = HAL_RCC_PSI_OUT_160MHZ;
    if (HAL_RCC_PSI_SetConfig(&psi) != HAL_OK)
    {
      return false;
    }
    if (HAL_RCC_PSIK_Enable(HAL_RCC_PSIK_DIV2) != HAL_OK)
    {
      return false;
    }
  }
  HAL_RCC_FDCAN_SetKernelClkSource(HAL_RCC_FDCAN_CLK_SRC_PSIK);

  return HAL_RCC_FDCAN_GetKernelClkFreq() == CAN_KERNEL_HZ;
}

// G4 의 HAL_FDCAN_MspInit 과 FORCE_RESET 자리 (HAL2 에는 Msp 가 없다)
void canMspInit(uint8_t ch)
{
  hal_gpio_config_t gpio_config;

  (void)ch;

  HAL_RCC_FDCAN_EnableClock();
  HAL_RCC_FDCAN_Reset();

  HAL_RCC_GPIOB_EnableClock();
  gpio_config.mode        = HAL_GPIO_MODE_ALTERNATE;
  gpio_config.pull        = HAL_GPIO_PULL_NO;
  gpio_config.speed       = HAL_GPIO_SPEED_FREQ_HIGH;
  gpio_config.output_type = HAL_GPIO_OUTPUT_PUSHPULL;
  gpio_config.alternate   = HAL_GPIO_AF9_FDCAN2;
  HAL_GPIO_Init(HAL_GPIOB, HAL_GPIO_PIN_5 | HAL_GPIO_PIN_13, &gpio_config);

  HAL_CORTEX_NVIC_SetPriority(FDCAN2_IT0_IRQn, HAL_CORTEX_NVIC_PREEMP_PRIORITY_6, HAL_CORTEX_NVIC_SUB_PRIORITY_0);
  HAL_CORTEX_NVIC_EnableIRQ(FDCAN2_IT0_IRQn);
}

void canMspDeInit(uint8_t ch)
{
  (void)ch;

  HAL_CORTEX_NVIC_DisableIRQ(FDCAN2_IT0_IRQn);
  HAL_GPIO_DeInit(HAL_GPIOB, HAL_GPIO_PIN_5 | HAL_GPIO_PIN_13);
  HAL_RCC_FDCAN_DisableClock();
}


#if CLI_USE(HW_CAN)
// 이 보드 확장 (can test): 시험용 메시지 i — 표준 · 확장 ID 를 번갈아, 길이는 DLC 를 돌려 가며
static void cliTestMsg(can_msg_t *p_msg, CanFrame_t frame, uint32_t i)
{
  CanDlc_t dlc = frame == CAN_CLASSIC ? (CanDlc_t)(i % 9) : (CanDlc_t)(i % 16);

  canMsgInit(p_msg, frame, (i & 1) ? CAN_EXT : CAN_STD, dlc);
  p_msg->id = (i & 1) ? (0x1234567 + i) & 0x1FFFFFFF : (0x100 + i) & 0x7FF;
  for (int j = 0; j < p_msg->length; j++)
  {
    p_msg->data[j] = (uint8_t)(i + j * 3);
  }
}

// 루프백 한 판: n 개를 보내고 받은 것을 견준다. 받은 시각(SOF) - 보내기 직전 시각도 잰다. 맞은 개수
static uint32_t cliTestLoop(CanMode_t mode, CanFrame_t frame, CanBaud_t baud, CanBaud_t baud_d, uint32_t n)
{
  const char *mode_str[]  = {"NORMAL", "MONITOR", "LOOPBACK", "LOOPBACK_EXT"};
  const char *frame_str[] = {"CLASSIC", "FD", "FD_BRS"};
  const char *baud_str[]  = {"100K", "125K", "250K", "500K", "1M", "2M", "4M", "5M"};
  can_msg_t   tx;
  can_msg_t   rx;
  uint32_t    ok    = 0;
  uint32_t    t_max = 0;
  uint32_t    t_sum = 0;
  uint32_t    bad_t = 0;

  if (!canOpen(_DEF_CAN1, mode, frame, baud, baud_d))
  {
    cliPrintf("  %-12s %-7s %4s/%-4s open fail\n", mode_str[mode], frame_str[frame], baud_str[baud], baud_str[baud_d]);
    return 0;
  }
  for (uint32_t i = 0; i < n; i++)
  {
    uint32_t t0  = micros();
    bool     got = false;

    cliTestMsg(&tx, frame, i);
    if (!canMsgWrite(_DEF_CAN1, &tx, 10))
      break;
    while (micros() - t0 < 20000)
    {
      if (canMsgAvailable(_DEF_CAN1))
      {
        canMsgRead(_DEF_CAN1, &rx);
        got = true;
        break;
      }
    }
    if (!got || rx.id != tx.id || rx.id_type != tx.id_type || rx.frame != tx.frame || rx.length != tx.length || memcmp(rx.data, tx.data, tx.length) != 0)
      continue;
    int32_t dt = (int32_t)(rx.time_us - t0);
    if (dt < 0 || dt > 20000)
      bad_t++;
    else
    {
      t_sum += dt;
      t_max  = (uint32_t)dt > t_max ? (uint32_t)dt : t_max;
    }
    ok++;
  }
  can_bus_status_t b;
  canGetBusStatus(_DEF_CAN1, &b);
  cliPrintf("  %-12s %-7s %4s/%-4s ok %4lu/%-4lu  sof us avg %4lu max %4lu bad %lu  err %lu tec %u\n",
            mode_str[mode], frame_str[frame], baud_str[baud], baud_str[baud_d], ok, n,
            ok > bad_t ? t_sum / (ok - bad_t) : 0, t_max, bad_t, b.errors, b.tec);
  canClose(_DEF_CAN1);
  return ok;
}

// 상대 없이 NORMAL 로 하나 보내기: 트랜시버가 되돌려 주면 ACK 오류(3), 안 되돌려 주면(STB 대기) BIT0 오류(5)
static uint8_t cliTestEcho(void)
{
  can_msg_t        tx;
  can_bus_status_t b = {0};

  if (!canOpen(_DEF_CAN1, CAN_NORMAL, CAN_CLASSIC, CAN_500K, CAN_500K))
    return 0;
  delay(2);
  cliTestMsg(&tx, CAN_CLASSIC, 8);
  canMsgWrite(_DEF_CAN1, &tx, 10);
  delay(5);
  canGetBusStatus(_DEF_CAN1, &b);
  cliPrintf("  NORMAL alone : lec %u tec %u errors %lu\n", b.lec, b.tec, b.errors);
  canClose(_DEF_CAN1);
  return b.lec;
}

void cliCmd(cli_args_t *args)
{
  bool ret = false;


  canLock();

  if (args->argc == 1 && args->isStr(0, "info"))
  {
    for (int i = 0; i < CAN_MAX_CH; i++)
    {
      if (can_tbl[i].is_open == true)
      {
        canInfoPrint(i);
        cliPrintf("is_open       : %d\n", can_tbl[i].is_open);

        cliPrintf("q_rx_full_cnt : %d\n", can_tbl[i].q_rx_full_cnt);
        cliPrintf("q_tx_full_cnt : %d\n", can_tbl[i].q_tx_full_cnt);
        cliPrintf("fifo_full_cnt : %d\n", can_tbl[i].fifo_full_cnt);
        cliPrintf("fifo_lost_cnt : %d\n", can_tbl[i].fifo_lost_cnt);
        cliPrintf("rx error cnt  : %d\n", canGetRxErrCount(i));
        cliPrintf("tx error cnt  : %d\n", canGetTxErrCount(i));
        canErrPrint(i);
        cliPrintf("\n");
      }
      else
      {
        cliPrintf("%d not open\n", i);
        cliPrintf("\n");
      }
    }
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "open"))
  {
    cliPrintf("ch    : 0~%d\n\n", CAN_MAX_CH - 1);
    cliPrintf("mode  : CAN_NORMAL\n");
    cliPrintf("        CAN_MONITOR\n");
    cliPrintf("        CAN_LOOPBACK\n");
    cliPrintf("        CAN_LOOPBACK_EXT\n\n");
    cliPrintf("frame : CAN_CLASSIC\n");
    cliPrintf("        CAN_FD_NO_BRS\n");
    cliPrintf("        CAN_FD_BRS\n\n");
    cliPrintf("baud  : CAN_100K\n");
    cliPrintf("        CAN_125K\n");
    cliPrintf("        CAN_250K\n");
    cliPrintf("        CAN_500K\n");
    cliPrintf("        CAN_1M\n");
    cliPrintf("        CAN_2M\n");
    cliPrintf("        CAN_4M\n");
    cliPrintf("        CAN_5M\n");
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "open") && args->isStr(1, "test"))
  {
    bool can_ret;

    can_ret = canOpen(_DEF_CAN1, CAN_LOOPBACK, CAN_FD_BRS, CAN_1M, CAN_5M);
    cliPrintf("canOpen() : %s\n", can_ret ? "True" : "False");
    canInfoPrint(_DEF_CAN1);
    ret = true;
  }

  if (args->argc == 6 && args->isStr(0, "open"))
  {
    uint8_t     ch;
    CanMode_t   mode        = CAN_NORMAL;
    CanFrame_t  frame       = CAN_CLASSIC;
    CanBaud_t   baud        = CAN_1M;
    CanBaud_t   baud_data   = CAN_1M;
    const char *mode_str[]  = {"CAN_NORMAL", "CAN_MONITOR", "CAN_LOOPBACK", "CAN_LOOPBACK_EXT"};
    const char *frame_str[] = {"CAN_CLASSIC", "CAN_FD_NO_BRS", "CAN_FD_BRS"};
    const char *baud_str[]  = {"CAN_100K", "CAN_125K", "CAN_250K", "CAN_500K", "CAN_1M", "CAN_2M", "CAN_4M", "CAN_5M"};

    ch = constrain(args->getData(1), 0, CAN_MAX_CH - 1);

    for (int i = 0; i < 4; i++)
    {
      if (args->isStr(2, mode_str[i]))
      {
        mode = i;
        break;
      }
    }
    for (int i = 0; i < 3; i++)
    {
      if (args->isStr(3, frame_str[i]))
      {
        frame = i;
        break;
      }
    }
    for (int i = 0; i < 8; i++)
    {
      if (args->isStr(4, baud_str[i]))
      {
        baud = i;
        break;
      }
    }
    for (int i = 0; i < 8; i++)
    {
      if (args->isStr(5, baud_str[i]))
      {
        baud_data = i;
        break;
      }
    }

    bool can_ret;

    can_ret = canOpen(ch, mode, frame, baud, baud_data);
    cliPrintf("canOpen() : %s\n", can_ret ? "True" : "False");
    ret = true;
  }

  if (args->argc == 2 && args->isStr(0, "read_test"))
  {
    uint32_t index = 0;
    uint8_t  ch;

    ch = constrain(args->getData(1), 0, CAN_MAX_CH - 1);


    while (cliKeepLoop())
    {
      if (canMsgAvailable(ch))
      {
        can_msg_t msg;

        canMsgRead(ch, &msg);

        index %= 1000;
        cliPrintf("ch %d %03d(R) <- id ", ch, index++);
        if (msg.frame != CAN_CLASSIC)
        {
          cliPrintf("fd ");
        }
        else
        {
          cliPrintf("   ");
        }
        if (msg.id_type == CAN_STD)
        {
          cliPrintf("std ");
        }
        else
        {
          cliPrintf("ext ");
        }
        cliPrintf(": 0x%08X, L:%02d, ", msg.id, msg.length);
        for (int i = 0; i < msg.length; i++)
        {
          cliPrintf("0x%02X ", msg.data[i]);
        }
        cliPrintf("\n");
      }
    }
    ret = true;
  }

  if (args->argc == 3 && args->isStr(0, "send_test"))
  {
    uint32_t   pre_time;
    uint32_t   index = 0;
    uint32_t   err_code;
    uint8_t    ch;
    CanFrame_t frame;

    ch = constrain(args->getData(1), 0, CAN_MAX_CH - 1);

    if (args->isStr(2, "can"))
      frame = CAN_CLASSIC;
    else
      frame = CAN_FD_BRS;

    err_code = can_tbl[_DEF_CAN1].err_code;

    pre_time = millis();
    while (cliKeepLoop())
    {
      can_msg_t msg;

      if (millis() - pre_time >= 1)
      {
        pre_time = millis();

        msg.frame   = frame;
        msg.id_type = CAN_EXT;
        msg.dlc     = CAN_DLC_2;
        msg.id      = 0x314;
        msg.length  = 2;
        msg.data[0] = 1;
        msg.data[1] = 2;
        if (canMsgWrite(ch, &msg, 10) > 0)
        {
          index %= 1000;
          cliPrintf("ch %d %03d(T) -> id ", ch, index++);
          if (msg.frame != CAN_CLASSIC)
          {
            cliPrintf("fd ");
          }
          else
          {
            cliPrintf("   ");
          }

          if (msg.id_type == CAN_STD)
          {
            cliPrintf("std ");
          }
          else
          {
            cliPrintf("ext ");
          }
          cliPrintf(": 0x%08X, L:%02d, ", msg.id, msg.length);
          for (int i = 0; i < msg.length; i++)
          {
            cliPrintf("0x%02X ", msg.data[i]);
          }
          cliPrintf("\n");
        }

        if (canGetRxErrCount(ch) > 0 || canGetTxErrCount(ch) > 0)
        {
          cliPrintf("ch %d ErrCnt : %d, %d\n", ch, canGetRxErrCount(ch), canGetTxErrCount(ch));
        }

        if (err_int_cnt > 0)
        {
          cliPrintf("ch %d Cnt : %d\n", ch, err_int_cnt);
          err_int_cnt = 0;
        }
      }

      if (can_tbl[ch].err_code != err_code)
      {
        cliPrintf("ch %d ErrCode : 0x%X\n", ch, can_tbl[ch].err_code);
        canErrPrint(ch);
        err_code = can_tbl[ch].err_code;
      }

      if (canUpdate())
      {
        cliPrintf("ch %d BusOff Recovery\n", ch);
      }


      if (canMsgAvailable(ch))
      {
        canMsgRead(ch, &msg);

        index %= 1000;
        cliPrintf("ch %d %03d(R) <- id ", ch, index++);
        if (msg.frame != CAN_CLASSIC)
        {
          cliPrintf("fd ");
        }
        else
        {
          cliPrintf("   ");
        }
        if (msg.id_type == CAN_STD)
        {
          cliPrintf("std ");
        }
        else
        {
          cliPrintf("ext ");
        }
        cliPrintf(": 0x%08X, L:%02d, ", msg.id, msg.length);
        for (int i = 0; i < msg.length; i++)
        {
          cliPrintf("0x%02X ", msg.data[i]);
        }
        cliPrintf("\n");
      }
    }
    ret = true;
  }

  // 이 보드 확장: 루프백 (내부 · 외부) 반복 시험과 트랜시버 되돌림 시험
  if ((args->argc == 1 || args->argc == 2) && args->isStr(0, "test"))
  {
    uint32_t n     = args->argc == 2 ? args->getData(1) : 100;
    uint32_t ok    = 0;
    uint32_t total = 0;

    cliPrintf("kernel : %lu Hz\n", HAL_RCC_FDCAN_GetKernelClkFreq());
    cliPrintf("loopback (%lu msg each):\n", n);
    for (int m = CAN_LOOPBACK; m <= CAN_LOOPBACK_EXT; m++)
    {
      ok    += cliTestLoop((CanMode_t)m, CAN_CLASSIC, CAN_500K, CAN_500K, n);
      ok    += cliTestLoop((CanMode_t)m, CAN_CLASSIC, CAN_1M, CAN_1M, n);
      ok    += cliTestLoop((CanMode_t)m, CAN_FD_NO_BRS, CAN_500K, CAN_500K, n);
      ok    += cliTestLoop((CanMode_t)m, CAN_FD_BRS, CAN_500K, CAN_2M, n);
      ok    += cliTestLoop((CanMode_t)m, CAN_FD_BRS, CAN_1M, CAN_4M, n);
      ok    += cliTestLoop((CanMode_t)m, CAN_FD_BRS, CAN_1M, CAN_5M, n);
      total += 6 * n;
    }
    cliPrintf("transceiver echo (no partner, lec 3 ACK = echo ok, lec 5 BIT0 = STB standby):\n");
    uint8_t lec = cliTestEcho();
    cliPrintf("result : loopback %lu/%lu %s, echo %s\n", ok, total, ok == total ? "PASS" : "FAIL",
              lec == 3 ? "PASS" : "FAIL");
    ret = true;
  }

  canUnLock();

  if (ret == false)
  {
    cliPrintf("can info\n");
    cliPrintf("can open\n");
    cliPrintf("can open ch[0~%d] mode frame baud fd_baud\n", CAN_MAX_CH - 1);
    cliPrintf("can open test\n");
    cliPrintf("can read_test ch[0~%d]\n", CAN_MAX_CH - 1);
    cliPrintf("can send_test ch[0~%d] can:fd\n", CAN_MAX_CH - 1);
    cliPrintf("can test [n]\n");
  }
}
#endif

#endif
