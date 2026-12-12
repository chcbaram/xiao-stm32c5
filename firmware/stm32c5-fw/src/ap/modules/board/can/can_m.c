#include "module.h"
#include "common/dev/dev.h"


#if defined(_USE_HW_CAN) && defined(_USE_HW_CMD)


/*
 * can — 장치 모듈 CAN (61 9절, 66b). FDCAN2 + TCAN3403
 *
 *   GUI 모듈 목록에 CAN 으로 올리고, CAN 명령(0x0300 대역, 61 3절)을 dev 의 process · update 콜백으로 받는다
 *   (cmd → dev → 콜백, 모듈은 cmd 를 부르지 않는다). GUI 는 이 모듈이 있으면 CAN 탭을 연다 (60 9절).
 *
 *   stm32g4-fdcan 의 ap/thread/manage/can.cpp 를 옮겼다. 페이로드는 baram-can-studio(판 2)와 같고
 *   번호만 0x0300 대역 (GUI 가 baram-can-proto · baram-can-core 를 그대로 쓴다).
 *   USB 송신 자리가 없으면 기다리지 않고 버리고 lost_usb 로 센다 (CAN 수신이 막히지 않게).
 *
 *   자기 스레드 canThread 가 받으면(수신 인터럽트) 또는 1 ms 마다 깨어: bus-off 복구 · 버스 상태 EVENT ·
 *   주기 송신 · 받은 프레임 (README 14). cmd 스레드의 update 는 USB 연결만 넘긴다.
 *   CAN 스레드는 attach 로 받은 cmd 의 드라이버에 꽂은 자기 cmd_t 로 보낸다 (쓰기는 드라이버가 uartLock 으로 나눈다).
 *   명령 처리(cmd 스레드)와 스레드 한 바퀴는 모듈 잠금으로 나눈다.
 */
#define CMD_CAN_OPEN          0x0300
#define CMD_CAN_CLOSE         0x0301
#define CMD_CAN_DATA          0x0302
#define CMD_CAN_ERR_INFO      0x0303
#define CMD_CAN_SET_FILTER    0x0304
#define CMD_CAN_GET_FILTER    0x0305
#define CMD_CAN_RX            0x0311
#define CMD_CAN_STAT          0x0312
#define CMD_CAN_PERIODIC_SET  0x0313
#define CMD_CAN_PERIODIC_STOP 0x0314
#define CMD_CAN_PERIODIC_STAT 0x0315
#define CMD_CAN_TIMING_SET    0x0316
#define CMD_CAN_TIMING_GET    0x0317
#define CMD_CAN_TIMING_CONST  0x0318

#define RX2_BATCH_MAX         480  // RX2 묶음 DATA 최대
#define RX2_BATCH_US          1000 // 첫 레코드를 넣은 뒤 이만큼 지나면 보낸다
#define PERIODIC_SLOTS        8    // 보드 주기 송신 슬롯
#define PERIODIC_MIN_US       100
#define PERIODIC_BURST_MAX    8 // 밀렸을 때 한 바퀴에 슬롯 하나가 이어 보내는 최대 수
#define CAN_DATA_WAIT_MS      2 // CAN_DATA: 송신 FIFO 자리를 기다리는 최대 시간

#define lock()                xSemaphoreTake(mutex_lock, portMAX_DELAY)
#define unLock()              xSemaphoreGive(mutex_lock)


// 보드 주기 송신 슬롯 하나. canMicros 시계로 때가 되면 송신 FIFO 에 넣는다
typedef struct
{
  bool      active;
  bool      report; // 스스로 멈췄다 → 바로 알린다
  uint32_t  period_us;
  uint32_t  count;  // 0 = 멈출 때까지
  uint32_t  sent;   // 실제로 나간 수 (송신 확인이 없으면 넣은 수)
  uint32_t  queued; // 송신 FIFO 에 넣은 수 (count 와 견준다)
  uint32_t  next_us;
  can_msg_t msg;
} periodic_t;


static bool     canModuleInit(void);
static void     canThread(void const *arg);
static bool     canCmdProcess(cmd_t *p_cmd);
static bool     canCmdProcessLocked(cmd_t *p_cmd);
static void     canCmdUpdate(cmd_t *p_cmd, bool is_connected);
static void     canCmdAttach(cmd_driver_t *p_driver);
static void     canCmdThreadUpdate(cmd_t *p_tx);
static bool     canRxIsr(uint8_t ch, CanEvent_t evt, can_msg_t *p_msg);
static void     canCmdOpen(cmd_t *p_cmd);
static void     canCmdClose(cmd_t *p_cmd);
static void     canCmdData(cmd_t *p_cmd);
static void     canCmdSetFilter(cmd_t *p_cmd);
static void     canCmdGetFilter(cmd_t *p_cmd);
static void     canCmdBusStatus(cmd_t *p_cmd);
static void     canCmdPeriodicSet(cmd_t *p_cmd);
static void     canCmdPeriodicStop(cmd_t *p_cmd);
static void     canCmdTimingSet(cmd_t *p_cmd);
static void     canCmdTimingGet(cmd_t *p_cmd);
static void     canCmdTimingConst(cmd_t *p_cmd);
static void     canCmdBusStatusUpdate(cmd_t *p_tx);
static void     canCmdRx1Update(cmd_t *p_tx);
static void     canCmdRx2Update(cmd_t *p_tx);
static void     canCmdStatUpdate(cmd_t *p_tx);
static void     canCmdPeriodicUpdate(cmd_t *p_tx);
static void     canCmdPeriodicClear(void);
static void     canCmdRx2Flush(cmd_t *p_tx);
static void     canCmdRx2Append(cmd_t *p_tx, uint32_t t_us, const can_msg_t *p_msg);
static void     canCmdRx2AppendErr(cmd_t *p_tx, const can_err_rec_t *p_err);
static bool     canCmdTxFree(uint32_t length);
static void     canCmdTimingPut(uint8_t *p_buf, const can_timing_t *p_timing);
static uint32_t canCmdBusStatusEncode(const can_bus_status_t *p_status, uint8_t *p_buf);
static void     cliCmd(cli_args_t *args);


static SemaphoreHandle_t mutex_lock;
static SemaphoreHandle_t sem_wake;
static cmd_t             can_tx;                // CAN 스레드가 보내는 cmd_t (attach 로 cmd 의 드라이버에 꽂는다)
static volatile bool     usb_connected = false; // update 가 넘겨 준 CDC 1 연결

static bool            is_open            = false;
static uint8_t         can_ch             = _DEF_CAN1;
static CanFilterType_t can_filter_type    = CAN_ID_MASK;
static CanIdType_t     can_filter_id_type = CAN_STD;
static uint32_t        can_filter_id1     = 0;
static uint32_t        can_filter_id2     = 0;

// RX2 (정밀 수신): 받은 프레임을 µs 시각 레코드로 묶어 CAN_RX 로 보낸다. CAN_STAT 은 1 초마다
static bool     rx2 = false;
static uint8_t  rx2_buf[RX2_BATCH_MAX];
static uint32_t rx2_len   = 0;
static uint32_t rx2_n     = 0;
static uint32_t rx2_t0    = 0;
static uint32_t lost_usb  = 0;
static uint32_t stat_ms   = 0;
static uint32_t stat_lost = 0;
// 오류 레코드와 시각 순서로 섞으려고 꺼내 둔 프레임 하나
static can_msg_t rx2_pend;
static bool      rx2_pend_valid = false;

static periodic_t periodic[PERIODIC_SLOTS];
static TickType_t periodic_tick    = 0;
static uint32_t   periodic_stat_ms = 0;

// 비트 타이밍: CAN_TIMING_SET 으로 맡아 둔 것. 열 때 옵션 bit3 이면 쓴다
static bool         timing_valid = false;
static can_timing_t timing_set;

// 버스 상태 EVENT: 마지막으로 PC 에 보낸 것
static bool             bus_sent_valid = false;
static can_bus_status_t bus_sent;
static uint32_t         bus_sent_time = 0;

static uint32_t rx_frame_cnt = 0;
static uint32_t tx_frame_cnt = 0;

// cmd 스레드 스택에 두지 않는다
static uint8_t resp_buf[64];

static const dev_mod_t can_dev =
{
  .kind    = DEV_KIND_CAN,
  .inst    = 0,
  .ver     = 1,
  .flags   = DEV_MOD_ENABLED | DEV_MOD_HAS_CMD | DEV_MOD_HAS_EVENT,
  .name    = "CAN",
  .pins    = {DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN, DEV_NO_PIN}, // PB5 · PB13 은 XIAO D 핀이 아니다 (트랜시버 채널)
  .process = canCmdProcess,
  .update  = canCmdUpdate,
  .attach  = canCmdAttach,
};


MODULE_DEF(can)
{
  .name     = "can",
  .priority = MODULE_PRI_NORMAL,
  .init     = canModuleInit,
};




bool canModuleInit(void)
{
  mutex_lock = xSemaphoreCreateMutex();
  sem_wake   = xSemaphoreCreateBinary();
  if (mutex_lock == NULL || sem_wake == NULL)
    return false;
  if (threadCreate("can", canThread, NULL, _HW_DEF_THREAD_CAN_PRI, _HW_DEF_THREAD_CAN_STACK) != true)
    return false;

  canAttachRxInterrupt(can_ch, canRxIsr);
  cliAdd("canbus", cliCmd);
  return devAdd(&can_dev);
}

void canThread(void const *arg)
{
  (void)arg;

  logPrintf("[OK] Thread Started : CAN\n");

  while (1)
  {
    xSemaphoreTake(sem_wake, 1); // 받으면 바로, 아니면 다음 틱

    lock();
    canCmdThreadUpdate(&can_tx);
    unLock();
  }
}

bool canCmdProcess(cmd_t *p_cmd)
{
  bool ret;


  if (p_cmd->packet.err_code != OK)
    return false;

  // CAN_DATA 는 송신 FIFO 에 넣는 동안만 잠근다 (확인은 잠그지 않고)
  if (p_cmd->packet.cmd == CMD_CAN_DATA)
  {
    canCmdData(p_cmd);
    return true;
  }

  lock();
  ret = canCmdProcessLocked(p_cmd);
  unLock();
  return ret;
}

bool canCmdProcessLocked(cmd_t *p_cmd)
{
  switch (p_cmd->packet.cmd)
  {
    case CMD_CAN_OPEN:
      canCmdOpen(p_cmd);
      return true;
    case CMD_CAN_CLOSE:
      canCmdClose(p_cmd);
      return true;
    case CMD_CAN_ERR_INFO:
      canCmdBusStatus(p_cmd);
      return true;
    case CMD_CAN_SET_FILTER:
      canCmdSetFilter(p_cmd);
      return true;
    case CMD_CAN_GET_FILTER:
      canCmdGetFilter(p_cmd);
      return true;
    case CMD_CAN_PERIODIC_SET:
      canCmdPeriodicSet(p_cmd);
      return true;
    case CMD_CAN_PERIODIC_STOP:
      canCmdPeriodicStop(p_cmd);
      return true;
    case CMD_CAN_TIMING_SET:
      canCmdTimingSet(p_cmd);
      return true;
    case CMD_CAN_TIMING_GET:
      canCmdTimingGet(p_cmd);
      return true;
    case CMD_CAN_TIMING_CONST:
      canCmdTimingConst(p_cmd);
      return true;
  }
  return false;
}

// cmd 가 CDC 1 을 연 뒤 한 번: CAN 스레드가 보낼 cmd_t 를 같은 드라이버에 꽂는다
void canCmdAttach(cmd_driver_t *p_driver)
{
  cmdInit(&can_tx, p_driver);
  cmdOpen(&can_tx);
}

// cmd 스레드: USB 연결만 넘긴다. 일은 CAN 스레드가 한다
void canCmdUpdate(cmd_t *p_cmd, bool is_connected)
{
  (void)p_cmd;
  usb_connected = is_connected;
}

void canCmdThreadUpdate(cmd_t *p_tx)
{
  bool       is_connected = usb_connected;
  TickType_t tick         = xTaskGetTickCount();


  canUpdate();

  // USB 가 끊기면(DTR 꺼짐) 버스도 닫는다
  if (is_open == true && is_connected != true)
  {
    canClose(can_ch);
    canCmdPeriodicClear();
    is_open = false;
    logPrintf("[  ] canCmdClose() : usb closed\n");
  }

  if (is_open != true)
    return;

  if (p_tx->is_open != true)
    return;

  canCmdBusStatusUpdate(p_tx);
  // 주기 송신은 틱마다 한 번. 받아서 깬 바퀴(틱 중간)에도 보내면 보내는 시각이 들쭉날쭉하다
  if (tick != periodic_tick)
  {
    periodic_tick = tick;
    canCmdPeriodicUpdate(p_tx);
  }
  if (rx2 == true)
  {
    canCmdRx2Update(p_tx);
    canCmdStatUpdate(p_tx);
  }
  else
  {
    canCmdRx1Update(p_tx);
  }
}

// 수신 인터럽트: 큐에서 꺼내지 않고(false) 스레드만 깨운다
bool canRxIsr(uint8_t ch, CanEvent_t evt, can_msg_t *p_msg)
{
  BaseType_t woken = pdFALSE;

  (void)ch;
  (void)evt;
  (void)p_msg;

  xSemaphoreGiveFromISR(sem_wake, &woken);
  portYIELD_FROM_ISR(woken);
  return false;
}


// CAN_OPEN: mode u8, frame u8, baud u8, baud_data u8, [flags u8]
//   flags bit0 자동 재전송, bit1 bus-off 수동 복구, bit2 정밀 수신(RX2), bit3 맡아 둔 비트 타이밍
void canCmdOpen(cmd_t *p_cmd)
{
  uint8_t   *p_data = p_cmd->packet.data;
  CanMode_t  mode;
  CanFrame_t frame;
  CanBaud_t  baud;
  CanBaud_t  baud_data;
  uint8_t    flags = 0;


  if (p_cmd->packet.length < 4)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }

  mode      = (CanMode_t)p_data[0];
  frame     = (CanFrame_t)p_data[1];
  baud      = (CanBaud_t)p_data[2];
  baud_data = (CanBaud_t)p_data[3];
  if (p_cmd->packet.length >= 5)
    flags = p_data[4];

  logPrintf("[  ] canCmdOpen()\n");
  logPrintf("     mode      : %d\n", mode);
  logPrintf("     frame     : %d\n", frame);
  logPrintf("     baud      : %d\n", baud);
  logPrintf("     baud_data : %d\n", baud_data);
  logPrintf("     flags     : 0x%X\n", flags);

  if (canIsOpen(can_ch) == true)
    canClose(can_ch);
  is_open = false;

  // 모드는 이 보드 확장 CAN_LOOPBACK_EXT 까지
  if ((uint32_t)mode > CAN_LOOPBACK_EXT || (uint32_t)frame > CAN_FD_BRS || (uint32_t)baud > CAN_1M || (uint32_t)baud_data > CAN_5M)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }

  if ((flags & 0x08) && timing_valid != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }
  canSetTiming(can_ch, (flags & 0x08) ? &timing_set : NULL);
  canSetOption(can_ch, (flags & 0x01) != 0, (flags & 0x02) == 0);

  rx2 = (flags & 0x04) != 0;
  canSetTxConfirm(can_ch, rx2); // 송신 확인은 RX2 와 함께: 나간 프레임을 TX 레코드로
  rx2_len        = 0;
  rx2_n          = 0;
  rx2_pend_valid = false;
  lost_usb       = 0;
  stat_ms        = millis() - 1000; // 열면 바로 한 번
  stat_lost      = 0;
  canCmdPeriodicClear();
  is_open = canOpen(can_ch, mode, frame, baud, baud_data);
  logPrintf("     is_open   : %s\n", is_open ? "True" : "False");

  // 열면 필터는 모두 받기로 (지난 연결의 필터를 다시 걸지 않는다)
  can_filter_type    = CAN_ID_MASK;
  can_filter_id_type = CAN_STD;
  can_filter_id1     = 0;
  can_filter_id2     = 0;
  bus_sent_valid     = false;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, is_open ? OK : ERR_CAN_NOT_OPEN, NULL, 0);
}

void canCmdClose(cmd_t *p_cmd)
{
  logPrintf("[  ] canCmdClose()\n");
  canClose(can_ch);
  canCmdPeriodicClear();
  is_open = false;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
}

// CAN_DATA (TYPE=CAN, 응답 없음): ms u16, frame u8, id_type u8, dlc u8, id u32, length u8, data
void canCmdData(cmd_t *p_cmd)
{
  uint8_t    *p_data = p_cmd->packet.data;
  can_msg_t   msg;
  CanFrame_t  frame;
  CanIdType_t id_type;
  CanDlc_t    dlc;
  uint32_t    id;
  uint8_t     length;
  uint32_t    tx_wait;


  if (is_open != true)
    return;
  // 헤더 10 B + 데이터가 패킷에 다 있어야 한다
  if (p_cmd->packet.length < 10)
    return;

  frame   = (CanFrame_t)p_data[2];
  id_type = (CanIdType_t)p_data[3];
  dlc     = (CanDlc_t)p_data[4];
  memcpy(&id, &p_data[5], 4);
  length = p_data[9];

  if ((uint32_t)frame > CAN_FD_BRS || (uint32_t)id_type > CAN_EXT || (uint32_t)dlc > CAN_DLC_64)
    return;
  if (frame == CAN_CLASSIC && dlc > CAN_DLC_8)
    return;
  if (canMsgInit(&msg, frame, id_type, dlc) != true)
    return;
  if (length != msg.length || p_cmd->packet.length < 10U + msg.length)
    return;

  memcpy(msg.data, &p_data[10], msg.length);
  msg.id     = id;
  msg.tx_tag = 1;

  // PASSIVE · BUS-OFF 면(ACK 없음 등) 송신 FIFO 가 비지 않으므로 기다리지 않고 버린다.
  // 기다리면 그동안 USB 를 읽지 못해 PC 의 쓰기가 막힌다. 정상일 때만 잠깐 자리를 기다린다.
  // 잠금은 넣는 동안만. 뮤텍스라 CAN 스레드가 기다리면 이 스레드가 우선순위를 물려받는다
  tx_wait = (canGetError(can_ch) & (CAN_ERR_PASSIVE | CAN_ERR_BUS_OFF)) ? 0 : CAN_DATA_WAIT_MS;
  lock();
  if (is_open && canMsgWrite(can_ch, &msg, tx_wait) == true)
    tx_frame_cnt++;
  unLock();
}

// CAN_SET_FILTER: type u8, id_type u8, id1 u32, id2 u32
void canCmdSetFilter(cmd_t *p_cmd)
{
  uint8_t *p_data = p_cmd->packet.data;


  if (is_open != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_NOT_OPEN, NULL, 0);
    return;
  }
  if (p_cmd->packet.length < 10 || p_data[0] > CAN_ID_RANGE || p_data[1] > CAN_EXT)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }

  can_filter_type    = (CanFilterType_t)p_data[0];
  can_filter_id_type = (CanIdType_t)p_data[1];
  memcpy(&can_filter_id1, &p_data[2], 4);
  memcpy(&can_filter_id2, &p_data[6], 4);

  canSetFilterType(can_filter_type);
  canConfigFilter(can_ch, 0, can_filter_id_type, can_filter_id1, can_filter_id2);

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
}

void canCmdGetFilter(cmd_t *p_cmd)
{
  if (is_open != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_NOT_OPEN, NULL, 0);
    return;
  }

  resp_buf[0] = (uint8_t)can_filter_type;
  resp_buf[1] = (uint8_t)can_filter_id_type;
  memcpy(&resp_buf[2], &can_filter_id1, 4);
  memcpy(&resp_buf[6], &can_filter_id2, 4);

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, 10);
}

void canCmdBusStatus(cmd_t *p_cmd)
{
  can_bus_status_t st;


  if (is_open != true || canGetBusStatus(can_ch, &st) != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_NOT_OPEN, NULL, 0);
    return;
  }
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, canCmdBusStatusEncode(&st, resp_buf));
}

// CAN_PERIODIC_SET: slot u8, 0 u8, period_us u32, count u32, id u32, flags u8, dlc u8, data
void canCmdPeriodicSet(cmd_t *p_cmd)
{
  uint8_t    *p_data = p_cmd->packet.data;
  uint32_t    len    = p_cmd->packet.length;
  uint8_t     slot;
  uint32_t    period;
  uint32_t    count;
  uint32_t    id;
  uint8_t     flags;
  uint8_t     dlc;
  CanFrame_t  frame;
  CanIdType_t id_type;
  can_msg_t   msg;
  periodic_t *p_slot;
  bool        restart;


  if (is_open != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_NOT_OPEN, NULL, 0);
    return;
  }
  if (len < 16)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }
  slot = p_data[0];
  if (slot >= PERIODIC_SLOTS)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_INVAILD_INDEX, NULL, 0);
    return;
  }
  memcpy(&period, &p_data[2], 4);
  memcpy(&count, &p_data[6], 4);
  memcpy(&id, &p_data[10], 4);
  flags = p_data[14];
  dlc   = p_data[15];

  frame   = (flags & 0x02) ? ((flags & 0x04) ? CAN_FD_BRS : CAN_FD_NO_BRS) : CAN_CLASSIC;
  id_type = (flags & 0x01) ? CAN_EXT : CAN_STD;
  if (period < PERIODIC_MIN_US || dlc > CAN_DLC_64 || (frame == CAN_CLASSIC && dlc > CAN_DLC_8) || canMsgInit(&msg, frame, id_type, (CanDlc_t)dlc) != true || len < 16U + msg.length)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }
  msg.id     = id & ((id_type == CAN_STD) ? 0x7FF : 0x1FFFFFFF);
  msg.tx_tag = (uint8_t)(2 + slot);
  memcpy(msg.data, &p_data[16], msg.length);

  p_slot            = &periodic[slot];
  restart           = (p_slot->active != true) || (p_slot->period_us != period);
  p_slot->msg       = msg;
  p_slot->count     = count;
  p_slot->period_us = period;
  if (restart)
  {
    // 새로 시작하거나 주기가 바뀌면 지금부터 센다 (데이터만 바뀌면 순서를 이어 간다)
    p_slot->sent    = 0;
    p_slot->queued  = 0;
    p_slot->next_us = canMicros();
    p_slot->active  = true;
  }
  p_slot->report = false;

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
}

// CAN_PERIODIC_STOP: slot u8 (0xFF = 모두)
void canCmdPeriodicStop(cmd_t *p_cmd)
{
  uint8_t slot = p_cmd->packet.length >= 1 ? p_cmd->packet.data[0] : 0xFF;
  bool    any  = false;


  if (slot == 0xFF)
  {
    for (int i = 0; i < PERIODIC_SLOTS; i++)
      periodic[i].active = false;
  }
  else if (slot < PERIODIC_SLOTS)
  {
    periodic[slot].active = false;
  }
  else
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_INVAILD_INDEX, NULL, 0);
    return;
  }

  // 남은 슬롯이 없으면 하드웨어에 남은 송신(ACK 가 없어 계속 다시 보내는 것)도 취소한다
  for (int i = 0; i < PERIODIC_SLOTS; i++)
    any |= periodic[i].active;
  if (any != true)
    canTxAbort(can_ch);

  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, NULL, 0);
}

// CAN_TIMING_SET: 레코드를 검사해 맡아 둔다 (다음 CAN_OPEN 옵션 bit3). 응답은 맡은 값 그대로
void canCmdTimingSet(cmd_t *p_cmd)
{
  uint8_t     *p_data = p_cmd->packet.data;
  can_timing_t t;


  if (p_cmd->packet.length < 13)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }
  memcpy(&t.n_brp, &p_data[0], 2);
  memcpy(&t.n_seg1, &p_data[2], 2);
  t.n_seg2     = p_data[4];
  t.n_sjw      = p_data[5];
  t.d_brp      = p_data[6];
  t.d_seg1     = p_data[7];
  t.d_seg2     = p_data[8];
  t.d_sjw      = p_data[9];
  t.tdc_mode   = p_data[10];
  t.tdc_offset = p_data[11];
  t.tdc_filter = p_data[12];

  // 범위 검사는 드라이버가 (지금 열린 버스에는 영향 없음: 열 때 bit3 이 없으면 다시 표로 돌린다)
  if (canSetTiming(can_ch, &t) != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_BAD_PARAM, NULL, 0);
    return;
  }
  canSetTiming(can_ch, NULL);
  timing_set   = t;
  timing_valid = true;

  canCmdTimingPut(resp_buf, &t);
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, 16);
}

// CAN_TIMING_GET: 지금 들어간 값 (레지스터)
void canCmdTimingGet(cmd_t *p_cmd)
{
  can_timing_t t;


  if (is_open != true || canGetTiming(can_ch, &t) != true)
  {
    cmdSendResp(p_cmd, p_cmd->packet.cmd, ERR_CAN_NOT_OPEN, NULL, 0);
    return;
  }
  canCmdTimingPut(resp_buf, &t);
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, 16);
}

// CAN_TIMING_CONST (48 B): clock u32, nominal 8 개 · data 8 개 (u16: tseg1 min · max, tseg2 min · max, sjw max,
// brp min · max · inc), TDC 6 개 (u16: offset min · max, filter min · max, 0, 0). FDCAN (G4 와 같은 IP)
void canCmdTimingConst(cmd_t *p_cmd)
{
  static const uint16_t c[22] = {
    2, 256, 2, 128, 128, 1, 512, 1, // nominal
    1, 32, 1, 16, 16, 1, 32, 1,     // data
    0, 127, 0, 127, 0, 0            // TDC
  };
  uint32_t clock = HAL_RCC_FDCAN_GetKernelClkFreq();


  memcpy(&resp_buf[0], &clock, 4);
  memcpy(&resp_buf[4], c, sizeof(c));
  cmdSendResp(p_cmd, p_cmd->packet.cmd, OK, resp_buf, 4 + sizeof(c));
}

// 버스 상태가 바뀌면 EVENT 로 알린다: 연 뒤 처음 한 번, 상태가 바뀌면 바로, 카운터만 바뀌면 100 ms 에 한 번까지.
// bus-off 자동 복구는 몇 ms 만에 끝나 상태로는 못 볼 수 있으므로, bus-off 횟수가 늘면 BUS-OFF 를 한 번 보낸다.
void canCmdBusStatusUpdate(cmd_t *p_tx)
{
  can_bus_status_t st;
  can_bus_status_t off;
  uint8_t          buf[16];
  bool             send = false;


  memset(&st, 0, sizeof(st)); // 채움 바이트까지 0 (memcmp 로 비교한다)
  if (canGetBusStatus(can_ch, &st) != true)
    return;

  if (bus_sent_valid != true)
  {
    send = true;
  }
  else if (st.bus_off != bus_sent.bus_off && st.state != CAN_BUS_OFF)
  {
    off       = st;
    off.state = CAN_BUS_OFF;
    cmdSend(p_tx, PKT_TYPE_EVENT, CMD_CAN_ERR_INFO, OK, buf, canCmdBusStatusEncode(&off, buf));
    send = true;
  }
  else if (st.state != bus_sent.state)
  {
    send = true;
  }
  else if (memcmp(&st, &bus_sent, sizeof(st)) != 0 && millis() - bus_sent_time >= 100)
  {
    send = true;
  }

  if (send == true)
  {
    cmdSend(p_tx, PKT_TYPE_EVENT, CMD_CAN_ERR_INFO, OK, buf, canCmdBusStatusEncode(&st, buf));
    bus_sent       = st;
    bus_sent_valid = true;
    bus_sent_time  = millis();
  }
}

// 예전 형식 (RX2 아님): 프레임 하나에 CAN_DATA 패킷 하나 (ms 16 비트)
void canCmdRx1Update(cmd_t *p_tx)
{
  can_msg_t msg;
  uint8_t   buf[10 + 64];
  uint32_t  stamp;
  uint32_t  index = 0;


  if (canMsgAvailable(can_ch) == 0)
    return;

  canMsgRead(can_ch, &msg);
  rx_frame_cnt++;

  stamp        = millis();
  buf[index++] = (uint8_t)(stamp >> 0);
  buf[index++] = (uint8_t)(stamp >> 8);
  buf[index++] = (uint8_t)msg.frame;
  buf[index++] = (uint8_t)msg.id_type;
  buf[index++] = (uint8_t)msg.dlc;
  memcpy(&buf[index], &msg.id, 4);
  index        += 4;
  buf[index++]  = (uint8_t)msg.length;
  memcpy(&buf[index], msg.data, msg.length);
  index += msg.length;

  // 패킷을 통째로 넣을 자리가 있을 때만 (PC 가 늦게 읽으면 기다리지 않고 버린다)
  if (canCmdTxFree(index))
    cmdSend(p_tx, PKT_TYPE_CAN, CMD_CAN_DATA, OK, buf, index);
  else
    lost_usb++;
}

// 받은 프레임과 오류를 시각 순서대로 섞어 레코드로 묶는다
void canCmdRx2Update(cmd_t *p_tx)
{
  can_err_rec_t er;
  bool          has_err;


  while (true)
  {
    if (rx2_pend_valid != true && canMsgAvailable(can_ch))
    {
      canMsgRead(can_ch, &rx2_pend);
      rx2_pend_valid = true;
    }
    has_err = canErrRecPeek(can_ch, &er);
    if (rx2_pend_valid != true && has_err != true)
      break;

    if (has_err && (rx2_pend_valid != true || (int32_t)(er.t_us - rx2_pend.time_us) <= 0))
    {
      canErrRecRead(can_ch, &er);
      canCmdRx2AppendErr(p_tx, &er);
    }
    else
    {
      canCmdRx2Append(p_tx, rx2_pend.time_us, &rx2_pend);
      // 슬롯이 보낸 것이 실제로 나갔으면 그 슬롯의 보낸 수
      if (rx2_pend.tx_tag >= 2 && rx2_pend.tx_tag - 2 < PERIODIC_SLOTS)
        periodic[rx2_pend.tx_tag - 2].sent++;
      if (rx2_pend.tx_tag == 0)
        rx_frame_cnt++;
      rx2_pend_valid = false;
    }
  }

  if (rx2_len > 0 && canMicros() - rx2_t0 >= RX2_BATCH_US)
    canCmdRx2Flush(p_tx);
}

// 1 초마다, 그리고 놓친 수가 늘면 바로 (100 ms 에 한 번까지)
void canCmdStatUpdate(cmd_t *p_tx)
{
  can_counters_t cnt;
  uint8_t        buf[32];
  uint32_t       now_ms = millis();
  uint32_t       lost;
  uint32_t       t;
  uint32_t       err_dropped;


  canGetCounters(can_ch, &cnt);
  lost = cnt.lost_hw + cnt.lost_queue + lost_usb;
  if ((now_ms - stat_ms < 1000) && (lost == stat_lost || now_ms - stat_ms < 100))
    return;

  t           = canMicros();
  err_dropped = canErrRecDropped(can_ch);
  memcpy(&buf[0], &t, 4);
  memcpy(&buf[4], &cnt.rx, 4);
  memcpy(&buf[8], &cnt.tx, 4);
  memcpy(&buf[12], &cnt.lost_hw, 4);
  memcpy(&buf[16], &cnt.lost_queue, 4);
  memcpy(&buf[20], &lost_usb, 4);
  memcpy(&buf[24], &cnt.tx_drop, 4);
  memcpy(&buf[28], &err_dropped, 4);
  if (canCmdTxFree(sizeof(buf)))
    cmdSend(p_tx, PKT_TYPE_EVENT, CMD_CAN_STAT, OK, buf, sizeof(buf));
  stat_ms   = now_ms;
  stat_lost = lost;
}

// 때가 된 슬롯을 보낸다. 밀린 것은 PERIODIC_BURST_MAX 까지 이어서. 슬롯 상태는 1 초마다 · 멈추면 바로 알린다
void canCmdPeriodicUpdate(cmd_t *p_tx)
{
  uint32_t    now    = canMicros();
  uint32_t    now_ms = millis();
  bool        any    = false;
  bool        report = false;
  periodic_t *p_slot;
  uint8_t     buf[PERIODIC_SLOTS * 6];
  uint32_t    n = 0;


  for (int i = 0; i < PERIODIC_SLOTS; i++)
  {
    p_slot = &periodic[i];
    if (p_slot->active != true)
    {
      report |= p_slot->report;
      continue;
    }
    any = true;
    // 밀린 만큼 이어서 보낸다 (주기가 스레드 틱보다 짧아도 수가 맞게). 못 넣으면 드라이버가 tx_drop 으로 센다.
    // 송신 확인(RX2)이면 나간 수는 TX 레코드로 센다
    for (int k = 0; k < PERIODIC_BURST_MAX && (int32_t)(now - p_slot->next_us) >= 0; k++)
    {
      p_slot->next_us += p_slot->period_us;
      if (canMsgWrite(can_ch, &p_slot->msg, 0) != true)
        break;
      p_slot->queued++;
      if (rx2 != true)
        p_slot->sent++;
      if (p_slot->count != 0 && p_slot->queued >= p_slot->count)
      {
        p_slot->active = false;
        p_slot->report = true;
        report         = true;
        break;
      }
    }
    // 그래도 밀렸으면(FIFO 가 찼거나 한참 늦음) 몰아 보내지 않고 다음 주기부터
    if ((int32_t)(now - p_slot->next_us) >= 0)
      p_slot->next_us = now + p_slot->period_us;
  }

  if (report || (any && now_ms - periodic_stat_ms >= 1000))
  {
    for (int i = 0; i < PERIODIC_SLOTS; i++)
    {
      p_slot = &periodic[i];
      if (p_slot->active || p_slot->report)
      {
        buf[n++] = (uint8_t)i;
        buf[n++] = p_slot->active ? 1 : 0;
        memcpy(&buf[n], &p_slot->sent, 4);
        n              += 4;
        p_slot->report  = false;
      }
    }
    if (n > 0 && canCmdTxFree(n))
      cmdSend(p_tx, PKT_TYPE_EVENT, CMD_CAN_PERIODIC_STAT, OK, buf, n);
    periodic_stat_ms = now_ms;
  }
}

void canCmdPeriodicClear(void)
{
  memset(periodic, 0, sizeof(periodic));
}

void canCmdRx2Flush(cmd_t *p_tx)
{
  if (rx2_len == 0)
    return;

  if (canCmdTxFree(rx2_len))
    cmdSend(p_tx, PKT_TYPE_CAN, CMD_CAN_RX, OK, rx2_buf, rx2_len);
  else
    lost_usb += rx2_n;
  rx2_len = 0;
  rx2_n   = 0;
}

// 레코드 하나를 묶음에 넣는다: t_us u32, id u32, flags u8, dlc u8, data.
// 보낸 것(tx_tag)이면 flags bit4, 주기 송신 슬롯이 보낸 것이면 bit6 과 id 의 bit 29..31 에 슬롯 번호
void canCmdRx2Append(cmd_t *p_tx, uint32_t t_us, const can_msg_t *p_msg)
{
  uint32_t size  = 10 + p_msg->length;
  uint8_t  flags = 0;
  uint32_t id    = p_msg->id;
  uint8_t *p;


  if (rx2_len + size > RX2_BATCH_MAX)
    canCmdRx2Flush(p_tx);
  if (rx2_len == 0)
    rx2_t0 = canMicros();

  if (p_msg->id_type == CAN_EXT) flags |= 0x01;
  if (p_msg->frame != CAN_CLASSIC) flags |= 0x02;
  if (p_msg->frame == CAN_FD_BRS) flags |= 0x04;
  if (p_msg->tx_tag != 0) flags |= 0x10;
  if (p_msg->tx_tag >= 2)
  {
    flags |= 0x40;
    id    |= (uint32_t)(p_msg->tx_tag - 2) << 29;
  }

  p = &rx2_buf[rx2_len];
  memcpy(&p[0], &t_us, 4);
  memcpy(&p[4], &id, 4);
  p[8] = flags;
  p[9] = (uint8_t)p_msg->dlc;
  memcpy(&p[10], p_msg->data, p_msg->length);
  rx2_len += size;
  rx2_n++;
}

// 오류 레코드: t_us, 종류 · 구간 · TEC · REC, flags 0x20, dlc 0
void canCmdRx2AppendErr(cmd_t *p_tx, const can_err_rec_t *p_err)
{
  uint8_t *p;


  if (rx2_len + 10 > RX2_BATCH_MAX)
    canCmdRx2Flush(p_tx);
  if (rx2_len == 0)
    rx2_t0 = canMicros();

  p = &rx2_buf[rx2_len];
  memcpy(&p[0], &p_err->t_us, 4);
  p[4]     = p_err->lec;
  p[5]     = p_err->phase;
  p[6]     = p_err->tec;
  p[7]     = p_err->rec;
  p[8]     = 0x20;
  p[9]     = 0;
  rx2_len += 10;
  rx2_n++;
}

// 패킷(헤더 9 B + 체크섬 1 B 포함)을 통째로 넣을 자리가 있나
bool canCmdTxFree(uint32_t length)
{
  return cdcTxFree(HW_CDC_CH_DATA) >= length + 10;
}

// 타이밍 레코드 16 B: n_brp u16, n_seg1 u16, n_seg2, n_sjw, d_brp, d_seg1, d_seg2, d_sjw, tdc_mode, tdc_offset, tdc_filter, 0 0 0
void canCmdTimingPut(uint8_t *p_buf, const can_timing_t *p_timing)
{
  memset(p_buf, 0, 16);
  memcpy(&p_buf[0], &p_timing->n_brp, 2);
  memcpy(&p_buf[2], &p_timing->n_seg1, 2);
  p_buf[4]  = p_timing->n_seg2;
  p_buf[5]  = p_timing->n_sjw;
  p_buf[6]  = p_timing->d_brp;
  p_buf[7]  = p_timing->d_seg1;
  p_buf[8]  = p_timing->d_seg2;
  p_buf[9]  = p_timing->d_sjw;
  p_buf[10] = p_timing->tdc_mode;
  p_buf[11] = p_timing->tdc_offset;
  p_buf[12] = p_timing->tdc_filter;
}

// 버스 상태 16 B: state, lec, dlec, 0, tec u16, rec u16, bus_off u32, errors u32
uint32_t canCmdBusStatusEncode(const can_bus_status_t *p_status, uint8_t *p_buf)
{
  p_buf[0] = p_status->state;
  p_buf[1] = p_status->lec;
  p_buf[2] = p_status->dlec;
  p_buf[3] = 0;
  memcpy(&p_buf[4], &p_status->tec, 2);
  memcpy(&p_buf[6], &p_status->rec, 2);
  memcpy(&p_buf[8], &p_status->bus_off, 4);
  memcpy(&p_buf[12], &p_status->errors, 4);
  return 16;
}


void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    cliPrintf("is_open  : %s\n", is_open ? "True" : "False");
    cliPrintf("rx2      : %s\n", rx2 ? "True" : "False");
    cliPrintf("rx frame : %d\n", (int)rx_frame_cnt);
    cliPrintf("tx frame : %d (from PC)\n", (int)tx_frame_cnt);
    cliPrintf("lost usb : %d\n", (int)lost_usb);
    for (int i = 0; i < PERIODIC_SLOTS; i++)
    {
      if (periodic[i].active)
        cliPrintf("slot %d   : id 0x%X, %d us, sent %d\n", i, (int)periodic[i].msg.id, (int)periodic[i].period_us,
                  (int)periodic[i].sent);
    }
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("canbus info\n");
  }
}

#endif
