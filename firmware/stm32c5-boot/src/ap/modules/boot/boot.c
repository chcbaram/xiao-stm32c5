#include "boot/boot.h"
#include "module.h"
#include "util_core.h"
#include "usb/usb.h"


/*
 * boot — 앱을 검사하고 넘어갈지 머물지, 슬롯을 옮길지 · 되돌릴지 (42 · 46 · 47, 40 3 · 4 · 8절)
 *
 *   내장 플래시 앱 영역 (hw_def.h)
 *     FLASH_ADDR_TAG    0x0801_8000  TAG 8 KB  firm_tag_t + 0x20 boot_slot_t. 페이지 하나라 앱을 건드리지 않고 지우고 쓴다
 *     FLASH_ADDR_FIRM   0x0801_A000  VECTOR 1 KB
 *     + FLASH_SIZE_VEC  0x0801_A400  firm_ver_t, 그 뒤 코드
 *
 *   외부 플래시 슬롯 (FLASH_ADDR_SLOT0 · 1). 앱이 받아 TAG 까지 쓰고 MODE_BIT_UPDATE 로 리셋한다
 *
 *   부팅 판정은 ap.c 의 bootUp() 이 한다. 슬롯 고르기 · 되돌리기는 stm32h5-w6300 stm32h5-boot 와 같다.
 */
#define BOOT_COPY_BUF_SIZE    1024      // 쿼드워드(16 B)의 배수
#define BOOT_CRC_BUF_SIZE     256


#if CLI_USE(HW_BOOT)
static void cliPrintSlot(const char *name, boot_slot_info_t *p_info);
static void cliPrintSlots(void);
static void cliCmd(cli_args_t *args);
#endif
static bool     bootModuleInit(void);
static uint16_t bootApplySlot(uint8_t index);
static bool     bootCopy(uint32_t dst_addr, uint32_t src_addr, uint32_t length);
static bool     bootReadHead(uint32_t addr, boot_slot_info_t *p_info);
static uint16_t bootVerifyImage(uint32_t tag_addr, uint32_t img_addr, firm_tag_t *p_tag);
static bool     bootCheckTag(const firm_tag_t *p_tag);
static bool     bootReadMeta(uint32_t tag_addr, boot_slot_t *p_meta);
static bool     bootReadMark(uint32_t addr, uint32_t magic);
static bool     bootWriteMark(uint32_t addr, uint32_t magic);
static bool     bootIsSameImage(const boot_slot_info_t *p_info, const boot_slot_info_t *p_firm);
static bool     bootIsNewer(uint32_t seq, uint32_t than);

static uint8_t copy_buf[BOOT_COPY_BUF_SIZE];
static uint8_t crc_buf[BOOT_CRC_BUF_SIZE];


MODULE_DEF(boot)
{
  .name     = "boot",
  .priority = MODULE_PRI_NORMAL,
  .init     = bootModuleInit
};




bool bootModuleInit(void)
{
#if CLI_USE(HW_BOOT)
  cliAdd("boot", cliCmd);
#endif
  return true;
}

uint16_t bootUpdateFirm(void)
{
  int8_t slot = bootGetPendingSlot();

  if (slot < 0)
    return ERR_BOOT_NO_PENDING;
  return bootApplySlot((uint8_t)slot);
}

uint16_t bootRestoreFirm(void)
{
  int8_t slot = bootGetNewestSlot();

  if (slot < 0)
    return ERR_BOOT_NO_PENDING;
  return bootApplySlot((uint8_t)slot);
}

uint16_t bootRollbackFirm(void)
{
  int8_t   slot     = bootGetRollbackSlot();
  int8_t   bad_slot = bootGetFirmSlot();
  uint16_t err_code;


  if (slot < 0)
    return ERR_BOOT_NO_PENDING;

  err_code = bootApplySlot((uint8_t)slot);
  if (err_code == OK && bad_slot >= 0)
  {
    logPrintf("[  ] boot : slot%d invalid\n", bad_slot);
    bootWriteMark(bootGetSlotAddr((uint8_t)bad_slot) + BOOT_SLOT_INVALID_OFFSET, BOOT_SLOT_INVALID_MAGIC);
  }
  return err_code;
}

BootImgType_t bootVerifyFirm(void)
{
  firm_tag_t tag;
  firm_ver_t ver;


  if (bootVerifyImage(FLASH_ADDR_TAG, FLASH_ADDR_FIRM, &tag) == OK)
    return BOOT_IMG_TAG;
  return bootGetVer(&ver) ? BOOT_IMG_VER : BOOT_IMG_NONE;
}

uint16_t bootJumpFirm(void)
{
  firm_ver_t    ver;
  BootImgType_t img;
  uint32_t      pre_time;


  pre_time = millis();
  img      = bootVerifyFirm();
  logPrintf("[  ] boot : app %s (%d ms)\n", bootImgStr(img), (int)(millis() - pre_time));

  if (img != BOOT_IMG_TAG || bootGetVer(&ver) != true)
  {
    return ERR_BOOT_INVALID_FW;
  }

  logPrintf("[  ] jump : 0x%08X  %s %s\n", (unsigned)ver.firm_addr, ver.name_str, ver.version_str);

  // 머문 뒤의 점프(boot jump · FW_JUMP)는 리셋이 아니다. 머물 때 원인을 지웠으므로(resetCommit)
  // 앱이 원인을 비었거나 PIN 으로 오해하지 않게 JUMP 를 남긴다 (44). 바로 점프는 원래 원인 그대로
  if (resetIsCommit())
    resetMarkReason(RESET_BIT_JUMP);

  // 앱이 USB 를 처음부터 연다. 열린 채 넘기지 않는다 (40 7절). 켜기 전(바로 점프)이면 블록 리셋만 한다
  usbDeInit();
  bspDeInit();
  bspJumpToAddr(ver.firm_addr);
  return ERR_BOOT_JUMP_TO_FW;
}

bool bootGetTag(firm_tag_t *p_tag)
{
  if (flashRead(FLASH_ADDR_TAG, (uint8_t *)p_tag, sizeof(firm_tag_t)) != true)
    return false;
  return bootCheckTag(p_tag);
}

bool bootGetVer(firm_ver_t *p_ver)
{
  if (flashRead(FLASH_ADDR_FIRM + FLASH_SIZE_VEC, (uint8_t *)p_ver, sizeof(firm_ver_t)) != true)
    return false;

  // 이름 · 판 글자가 끝나지 않은 채 오면 찍을 때 넘친다
  p_ver->version_str[sizeof(p_ver->version_str) - 1] = 0;
  p_ver->name_str[sizeof(p_ver->name_str) - 1]       = 0;

  return p_ver->magic_number == VERSION_MAGIC_NUMBER;
}

bool bootWriteTag(uint32_t fw_size, uint16_t *p_crc)
{
  firm_tag_t tag;
  uint16_t   crc;


  if (fw_size == 0 || fw_size > FLASH_SIZE_FIRM)
    return false;
  if (bootCalcCrc(FLASH_ADDR_FIRM, fw_size, &crc) != true)
    return false;

  memset(&tag, 0, sizeof(tag));
  tag.magic_number = TAG_MAGIC_NUMBER;
  tag.fw_addr      = FLASH_ADDR_FIRM;
  tag.fw_size      = fw_size;
  tag.fw_crc       = crc;
  tag.tag_crc      = utilCalcCRC(0, (uint8_t *)&tag, sizeof(tag) - 4);

  if (flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG) != true)
    return false;
  if (flashWrite(FLASH_ADDR_TAG, (uint8_t *)&tag, sizeof(tag)) != true)
    return false;

  if (p_crc != NULL)
    *p_crc = tag.fw_crc;
  return true;
}

uint32_t bootGetSlotAddr(uint8_t index)
{
  const uint32_t addr_tbl[FLASH_SLOT_MAX] = {FLASH_ADDR_SLOT0, FLASH_ADDR_SLOT1};

  if (index >= FLASH_SLOT_MAX)
    return 0;
  return addr_tbl[index];
}

bool bootGetSlotInfo(uint8_t index, boot_slot_info_t *p_info)
{
  firm_tag_t tag;


  memset(p_info, 0, sizeof(boot_slot_info_t));
  p_info->index = (int8_t)index;
  p_info->addr  = bootGetSlotAddr(index);

  if (index >= FLASH_SLOT_MAX)
    return false;
  if (bootReadHead(p_info->addr, p_info) != true)
    return false;
  if (bootVerifyImage(p_info->addr, p_info->addr + BOOT_SLOT_HDR_SIZE, &tag) != OK)
    return false;

  p_info->valid = true;
  return true;
}

// 앱 seq 는 메타가 있으면 메타, 같은 이미지가 든 슬롯이 있으면 그 슬롯의 seq 와 확인 여부
bool bootGetFirmInfo(boot_slot_info_t *p_info)
{
  firm_tag_t       tag;
  boot_slot_t      meta;
  boot_slot_info_t head;
  int8_t           slot;


  memset(p_info, 0, sizeof(boot_slot_info_t));
  p_info->index = -1;
  p_info->addr  = FLASH_ADDR_FIRM;

  if (bootVerifyImage(FLASH_ADDR_TAG, FLASH_ADDR_FIRM, &tag) != OK)
    return false;

  p_info->valid     = true;
  p_info->confirmed = true;
  p_info->seq       = bootReadMeta(FLASH_ADDR_TAG, &meta) ? meta.seq : 0;
  p_info->fw_size   = tag.fw_size;
  p_info->fw_crc    = tag.fw_crc;

  slot = bootGetFirmSlot();
  if (slot >= 0 && bootReadHead(bootGetSlotAddr((uint8_t)slot), &head) == true)
  {
    p_info->seq       = head.seq;
    p_info->confirmed = head.confirmed;
  }
  return true;
}

// 이미지 CRC 를 보지 않아 부팅마다 불러도 빠르다
int8_t bootGetFirmSlot(void)
{
  firm_tag_t       tag;
  boot_slot_t      meta;
  boot_slot_info_t head;
  bool             has_seq;
  int8_t           sel     = -1;
  uint32_t         sel_seq = 0;


  if (flashRead(FLASH_ADDR_TAG, (uint8_t *)&tag, sizeof(tag)) != true || bootCheckTag(&tag) != true)
    return -1;
  has_seq = bootReadMeta(FLASH_ADDR_TAG, &meta);

  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (bootReadHead(bootGetSlotAddr(i), &head) != true)
      continue;
    if (head.fw_size != tag.fw_size || head.fw_crc != tag.fw_crc)
      continue;
    if (has_seq == true && head.seq != meta.seq)
      continue;

    if (sel < 0 || bootIsNewer(head.seq, sel_seq))
    {
      sel     = (int8_t)i;
      sel_seq = head.seq;
    }
  }
  return sel;
}

bool bootIsFirmConfirmed(void)
{
  boot_slot_info_t head;
  int8_t           slot = bootGetFirmSlot();

  if (slot < 0)
    return true;
  if (bootReadHead(bootGetSlotAddr((uint8_t)slot), &head) != true)
    return true;
  return head.confirmed;
}

// 앱 seq 를 모르면(0) 앱과 다른 슬롯은 모두 새것으로 본다. 그래서 업데이트 요청은 받은 직후에만 남긴다 (cmd_boot RESET)
int8_t bootGetPendingSlot(void)
{
  boot_slot_info_t firm;
  boot_slot_info_t info;
  int8_t           sel     = -1;
  uint32_t         sel_seq = 0;


  bootGetFirmInfo(&firm);

  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (bootGetSlotInfo(i, &info) != true)
      continue;
    if (bootIsSameImage(&info, &firm))
      continue;
    if (firm.seq != 0 && bootIsNewer(info.seq, firm.seq) != true)
      continue;

    if (sel < 0 || bootIsNewer(info.seq, sel_seq))
    {
      sel     = (int8_t)i;
      sel_seq = info.seq;
    }
  }
  return sel;
}

int8_t bootGetNewestSlot(void)
{
  boot_slot_info_t info;
  int8_t           sel     = -1;
  uint32_t         sel_seq = 0;


  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (bootGetSlotInfo(i, &info) != true)
      continue;

    if (sel < 0 || bootIsNewer(info.seq, sel_seq))
    {
      sel     = (int8_t)i;
      sel_seq = info.seq;
    }
  }
  return sel;
}

// 앱 seq 를 모르면 되돌리지 않는다. 엉뚱한 판으로 되돌리는 것이 아무것도 안 하는 것보다 나쁘다 (h5)
int8_t bootGetRollbackSlot(void)
{
  boot_slot_info_t firm;
  boot_slot_info_t info;
  int8_t           sel           = -1;
  uint32_t         sel_seq       = 0;
  bool             sel_confirmed = false;


  if (bootGetFirmInfo(&firm) != true || firm.seq == 0)
    return -1;

  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (bootGetSlotInfo(i, &info) != true)
      continue;
    if (bootIsSameImage(&info, &firm))
      continue;
    if (bootIsNewer(firm.seq, info.seq) != true)
      continue;

    if (sel < 0
        || (info.confirmed == true && sel_confirmed != true)
        || (info.confirmed == sel_confirmed && bootIsNewer(info.seq, sel_seq)))
    {
      sel           = (int8_t)i;
      sel_seq       = info.seq;
      sel_confirmed = info.confirmed;
    }
  }
  return sel;
}

uint32_t bootGetNextSeq(void)
{
  boot_slot_info_t info;
  uint32_t         seq;


  bootGetFirmInfo(&info);
  seq = info.seq;

  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (bootGetSlotInfo(i, &info) == true && bootIsNewer(info.seq, seq))
      seq = info.seq;
  }

  seq++;
  if (seq == 0)
    seq = 1;
  return seq;
}

bool bootCalcCrc(uint32_t addr, uint32_t length, uint16_t *p_crc)
{
  uint16_t crc = 0;
  uint32_t n;


  for (uint32_t i = 0; i < length; i += n)
  {
    n = constrain(length - i, 0, BOOT_CRC_BUF_SIZE);
    if (flashRead(addr + i, crc_buf, n) != true)
      return false;
    crc = utilCalcCRC(crc, crc_buf, n);
  }
  *p_crc = crc;
  return true;
}

// USB 를 열기 전이라 LED 로만 알린다 (옮기는 동안 조각마다 토글). 옮긴 앱은 새로 세므로 시도 · 폴트 횟수를 지운다
uint16_t bootApplySlot(uint8_t index)
{
  boot_slot_info_t info;
  firm_tag_t       tag;
  boot_slot_t      meta;
  uint32_t         pre_time;


  if (bootGetSlotInfo(index, &info) != true)
    return ERR_BOOT_INVALID_FW;

  pre_time = millis();
  logPrintf("[  ] boot : slot%d seq %u, %d B crc 0x%04X -> app\n",
            index, (unsigned)info.seq, (int)info.fw_size, (unsigned)info.fw_crc);

  // TAG 를 먼저 지우고 마지막에 쓴다. 옮기다 꺼지면 앱이 무효라 다음 부팅에 bootRestoreFirm() 이 다시 옮긴다
  if (flashErase(FLASH_ADDR_TAG, FLASH_SIZE_TAG) != true)
    return ERR_BOOT_FLASH_ERASE;
  if (bootCopy(FLASH_ADDR_FIRM, info.addr + BOOT_SLOT_HDR_SIZE, info.fw_size) != true)
    return ERR_BOOT_FLASH_WRITE;

  if (flashRead(info.addr, (uint8_t *)&tag, sizeof(tag)) != true)
    return ERR_BOOT_FLASH_READ;
  if (flashRead(info.addr + BOOT_SLOT_META_OFFSET, (uint8_t *)&meta, sizeof(meta)) != true)
    return ERR_BOOT_FLASH_READ;
  if (flashWrite(FLASH_ADDR_TAG + BOOT_SLOT_META_OFFSET, (uint8_t *)&meta, sizeof(meta)) != true)
    return ERR_BOOT_FLASH_WRITE;
  if (flashWrite(FLASH_ADDR_TAG, (uint8_t *)&tag, sizeof(tag)) != true)
    return ERR_BOOT_FLASH_WRITE;

  if (bootVerifyFirm() != BOOT_IMG_TAG)
    return ERR_BOOT_FW_CRC;

  resetConfirmBoot();
  logPrintf("[  ] boot : update ok, %d ms\n", (int)(millis() - pre_time));
  return OK;
}

bool bootCopy(uint32_t dst_addr, uint32_t src_addr, uint32_t length)
{
  uint32_t n;


  if (flashErase(dst_addr, length) != true)
    return false;

  for (uint32_t i = 0; i < length; i += n)
  {
    n = constrain(length - i, 0, BOOT_COPY_BUF_SIZE);
    if (flashRead(src_addr + i, copy_buf, n) != true)
      return false;
    if (flashWrite(dst_addr + i, copy_buf, n) != true)
      return false;
    if ((i % (8 * BOOT_COPY_BUF_SIZE)) == 0)
      ledToggle(_DEF_LED1);
  }
  return true;
}

// 슬롯 머리: TAG · 메타 · 표시. 이미지 CRC 는 보지 않는다. 버린 슬롯은 false
bool bootReadHead(uint32_t addr, boot_slot_info_t *p_info)
{
  firm_tag_t  tag;
  boot_slot_t meta;


  if (flashRead(addr, (uint8_t *)&tag, sizeof(tag)) != true || bootCheckTag(&tag) != true)
    return false;
  if (bootReadMeta(addr, &meta) != true)
    return false;
  if (bootReadMark(addr + BOOT_SLOT_INVALID_OFFSET, BOOT_SLOT_INVALID_MAGIC) == true)
    return false;

  p_info->seq       = meta.seq;
  p_info->fw_size   = tag.fw_size;
  p_info->fw_crc    = tag.fw_crc;
  p_info->confirmed = bootReadMark(addr + BOOT_SLOT_CONFIRM_OFFSET, BOOT_SLOT_CONFIRM_MAGIC);
  return true;
}

uint16_t bootVerifyImage(uint32_t tag_addr, uint32_t img_addr, firm_tag_t *p_tag)
{
  firm_ver_t ver;
  uint16_t   crc;


  if (flashRead(tag_addr, (uint8_t *)p_tag, sizeof(firm_tag_t)) != true)
    return ERR_BOOT_FLASH_READ;
  if (bootCheckTag(p_tag) != true)
    return ERR_BOOT_TAG_MAGIC;

  // 이미지가 신고한 크기와 다르면 옛 TAG 다 (앱만 새로 쓰고 TAG 는 그대로인 경우)
  if (flashRead(img_addr + FLASH_SIZE_VEC, (uint8_t *)&ver, sizeof(ver)) != true)
    return ERR_BOOT_FLASH_READ;
  if (ver.magic_number != VERSION_MAGIC_NUMBER || ver.firm_addr != FLASH_ADDR_FIRM || ver.firm_size != p_tag->fw_size)
    return ERR_BOOT_INVALID_FW;

  if (bootCalcCrc(img_addr, p_tag->fw_size, &crc) != true)
    return ERR_BOOT_FLASH_READ;
  if (crc != p_tag->fw_crc)
    return ERR_BOOT_FW_CRC;
  return OK;
}

bool bootCheckTag(const firm_tag_t *p_tag)
{
  if (p_tag->magic_number != TAG_MAGIC_NUMBER)
    return false;
  if (p_tag->tag_crc != utilCalcCRC(0, (uint8_t *)p_tag, sizeof(firm_tag_t) - 4))
    return false;
  if (p_tag->fw_addr != FLASH_ADDR_FIRM)
    return false;
  if (p_tag->fw_size == 0 || p_tag->fw_size > FLASH_SIZE_FIRM)
    return false;
  return true;
}

bool bootReadMeta(uint32_t tag_addr, boot_slot_t *p_meta)
{
  if (flashRead(tag_addr + BOOT_SLOT_META_OFFSET, (uint8_t *)p_meta, sizeof(boot_slot_t)) != true)
    return false;
  if (p_meta->magic != BOOT_SLOT_MAGIC || p_meta->seq == 0)
    return false;
  return p_meta->crc == utilCalcCRC(0, (uint8_t *)p_meta, sizeof(boot_slot_t) - 4);
}

bool bootReadMark(uint32_t addr, uint32_t magic)
{
  uint32_t data = 0;

  if (flashRead(addr, (uint8_t *)&data, sizeof(data)) != true)
    return false;
  return data == magic;
}

// 지운 칸(0xFF)에 한 번 쓴다. 슬롯을 지우지 않고 쓸 수 있다 (NOR 는 1 → 0 만 쓴다)
bool bootWriteMark(uint32_t addr, uint32_t magic)
{
  uint32_t data[4] = {magic, 0xFFFFFFFFU, 0xFFFFFFFFU, 0xFFFFFFFFU};

  if (flashWrite(addr, (uint8_t *)data, sizeof(data)) != true)
    return false;
  return bootReadMark(addr, magic);
}

bool bootIsSameImage(const boot_slot_info_t *p_info, const boot_slot_info_t *p_firm)
{
  return p_firm->valid && p_info->fw_size == p_firm->fw_size && p_info->fw_crc == p_firm->fw_crc;
}

// seq 가 넘쳐 0xFFFFFFFF → 1 로 돌아도 차이로 비교한다 (살아 있는 seq 들이 2^31 안에 있으면 맞다)
bool bootIsNewer(uint32_t seq, uint32_t than)
{
  return (int32_t)(seq - than) > 0;
}

const char *bootImgStr(BootImgType_t img)
{
  switch (img)
  {
    case BOOT_IMG_TAG: return "TAG (valid)";
    case BOOT_IMG_VER: return "VER (no or wrong TAG)";
    case BOOT_IMG_RAW: return "RAW";
    default:           return "NONE";
  }
}


#if CLI_USE(HW_BOOT)
void cliPrintSlot(const char *name, boot_slot_info_t *p_info)
{
  if (p_info->valid != true)
  {
    cliPrintf("%-6s: 0x%08X  none\n", name, (unsigned)p_info->addr);
    return;
  }
  cliPrintf("%-6s: 0x%08X  seq %u  %d B  crc 0x%04X  %s\n", name, (unsigned)p_info->addr,
            (unsigned)p_info->seq, (int)p_info->fw_size, (unsigned)p_info->fw_crc,
            p_info->confirmed ? "confirmed" : "-");
}

void cliPrintSlots(void)
{
  boot_slot_info_t info;
  char             name[8];

  bootGetFirmInfo(&info);
  cliPrintSlot("firm", &info);
  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    bootGetSlotInfo(i, &info);
    snprintf(name, sizeof(name), "slot%d", i);
    cliPrintSlot(name, &info);
  }
  cliPrintf("firm slot : %d\n", bootGetFirmSlot());
  cliPrintf("pending   : %d\n", bootGetPendingSlot());
  cliPrintf("rollback  : %d\n", bootGetRollbackSlot());
  cliPrintf("boot try  : %d / %d\n", (int)resetGetBootTry(), HW_BOOT_TRY_MAX);
  cliPrintf("fault cnt : %d / %d\n", (int)resetGetFaultCount(), HW_BOOT_FAULT_MAX);
}

void cliCmd(cli_args_t *args)
{
  bool ret = false;


  if (args->argc == 1 && args->isStr(0, "info"))
  {
    firm_tag_t    tag;
    firm_ver_t    ver;
    uint32_t      pre_time;
    BootImgType_t img;

    if (bootGetVer(&ver) == true)
    {
      cliPrintf("ver  : %s %s\n", ver.name_str, ver.version_str);
      cliPrintf("       addr 0x%08X  size %d\n", (unsigned)ver.firm_addr, (int)ver.firm_size);
    }
    else
    {
      cliPrintf("ver  : none\n");
    }

    if (bootGetTag(&tag) == true)
    {
      cliPrintf("tag  : addr 0x%08X  size %d  crc 0x%04X\n",
                (unsigned)tag.fw_addr, (int)tag.fw_size, (unsigned)tag.fw_crc);
    }
    else
    {
      cliPrintf("tag  : none\n");
    }

    pre_time = millis();
    img      = bootVerifyFirm();
    cliPrintf("img  : %s  (%d ms)\n", bootImgStr(img), (int)(millis() - pre_time));
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "slot"))
  {
    cliPrintSlots();
    ret = true;
  }

  if (args->argc == 1 && args->isStr(0, "jump"))
  {
    cliPrintf("jump...\n");
    delay(50);              // 위 글자가 PC 로 나가게
    uint16_t err_code = bootJumpFirm();   // 성공하면 돌아오지 않는다 (USB 는 bootJumpFirm 이 닫는다)
    cliPrintf("jump failed, err 0x%04X\n", err_code);
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("boot info\n");
    cliPrintf("boot slot\n");
    cliPrintf("boot jump\n");
  }
}
#endif
