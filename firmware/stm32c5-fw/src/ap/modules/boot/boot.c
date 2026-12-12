#include "boot/boot.h"
#include "module.h"
#include "util_core.h"
#include "usb/usb.h"


/*
 * boot — 외부 플래시 슬롯에 새 이미지를 받고, 새 앱이 정상으로 떴다고 확인한다 (46 · 47, 40 4 · 8절)
 *
 *   슬롯 고르기 · 판정은 부트로더 boot.c 와 같은 코드다 (stm32h5-w6300 stm32h5-fw 와 같다).
 *   cmd_boot 이 bootGetWriteSlot() 슬롯에 받고 bootCommitSlot() 으로 TAG 를 쓴 뒤 MODE_BIT_UPDATE 로 리셋한다.
 *   확인은 USB 가 붙고 HW_BOOT_CONFIRM_MS 동안 살아 있을 때 (USB 가 업데이트의 유일한 길이라서).
 *   USB 가 끝내 붙지 않아도 HW_BOOT_CONFIRM_NO_USB_MS 가 지나면 확인한다 (배터리로만 쓸 때).
 */
#define BOOT_CRC_BUF_SIZE     256       // cmd 스레드 스택에 두지 않는다


#if CLI_USE(HW_BOOT)
static void cliPrintSlot(const char *name, boot_slot_info_t *p_info);
static void cliPrintSlots(void);
static void cliCmd(cli_args_t *args);
#endif
static bool     bootModuleInit(void);
static void     bootModuleUpdate(void const *arg);
static bool     bootReadHead(uint32_t addr, boot_slot_info_t *p_info);
static uint16_t bootVerifyImage(uint32_t tag_addr, uint32_t img_addr, firm_tag_t *p_tag);
static bool     bootCheckTag(const firm_tag_t *p_tag);
static bool     bootReadMeta(uint32_t tag_addr, boot_slot_t *p_meta);
static bool     bootReadMark(uint32_t addr, uint32_t magic);
static bool     bootWriteMark(uint32_t addr, uint32_t magic);
static bool     bootIsSameImage(const boot_slot_info_t *p_info, const boot_slot_info_t *p_firm);
static bool     bootIsNewer(uint32_t seq, uint32_t than);

static uint8_t crc_buf[BOOT_CRC_BUF_SIZE];


MODULE_DEF(boot)
{
  .name     = "boot",
  .priority = MODULE_PRI_NORMAL,
  .init     = bootModuleInit,
  .update   = bootModuleUpdate
};




bool bootModuleInit(void)
{
#if CLI_USE(HW_BOOT)
  cliAdd("boot", cliCmd);
#endif
  return true;
}

void bootModuleUpdate(void const *arg)
{
  static bool is_done = false;
  bool        is_usb;


  if (is_done == true || millis() < HW_BOOT_CONFIRM_MS)
    return;

  is_usb = usbIsConnect();
  if (is_usb != true && millis() < HW_BOOT_CONFIRM_NO_USB_MS)
    return;

  is_done = true;
  logPrintf("[%s] boot : confirm (%s, %d ms)\n", bootConfirmFirm() ? "  " : "E_",
            is_usb ? "usb" : "no usb", (int)millis());
}

// 받을 슬롯: 버린(맞지 않는) 슬롯 → 가장 오래된 슬롯. 지금 앱이 든 슬롯과 가장 새 확인된 이미지는 되돌릴 곳이라 남긴다
int8_t bootGetWriteSlot(void)
{
  boot_slot_info_t info[FLASH_SLOT_MAX];
  int8_t           firm_slot = bootGetFirmSlot();
  int8_t           good_slot = -1;
  int8_t           sel       = -1;


  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (bootGetSlotInfo(i, &info[i]) != true)
      return (int8_t)i;
  }
  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (info[i].confirmed == true && (good_slot < 0 || bootIsNewer(info[i].seq, info[good_slot].seq)))
      good_slot = (int8_t)i;
  }
  for (uint8_t i = 0; i < FLASH_SLOT_MAX; i++)
  {
    if (i == firm_slot || i == good_slot)
      continue;
    if (sel < 0 || bootIsNewer(info[sel].seq, info[i].seq))
      sel = (int8_t)i;
  }
  return sel;
}

// TAG 가 커밋 표시다. 메타를 먼저 쓴다
uint16_t bootCommitSlot(uint8_t index, uint32_t fw_size, uint16_t *p_crc)
{
  uint32_t         addr = bootGetSlotAddr(index);
  boot_slot_info_t info;
  firm_tag_t       tag;
  boot_slot_t      meta;
  uint16_t         crc;


  if (index >= FLASH_SLOT_MAX || fw_size == 0 || fw_size > FLASH_SIZE_FIRM)
    return ERR_BOOT_WRONG_RANGE;
  if (bootCalcCrc(addr + BOOT_SLOT_HDR_SIZE, fw_size, &crc) != true)
    return ERR_BOOT_FLASH_READ;

  meta.magic = BOOT_SLOT_MAGIC;
  meta.seq   = bootGetNextSeq();
  meta.flags = 0xFFFFFFFFU;
  meta.crc   = utilCalcCRC(0, (uint8_t *)&meta, sizeof(meta) - 4);

  memset(&tag, 0, sizeof(tag));
  tag.magic_number = TAG_MAGIC_NUMBER;
  tag.fw_addr      = FLASH_ADDR_FIRM;
  tag.fw_size      = fw_size;
  tag.fw_crc       = crc;
  tag.tag_crc      = utilCalcCRC(0, (uint8_t *)&tag, sizeof(tag) - 4);

  if (flashWrite(addr + BOOT_SLOT_META_OFFSET, (uint8_t *)&meta, sizeof(meta)) != true)
    return ERR_BOOT_FLASH_WRITE;
  if (flashWrite(addr, (uint8_t *)&tag, sizeof(tag)) != true)
    return ERR_BOOT_FLASH_WRITE;
  if (bootGetSlotInfo(index, &info) != true)
    return ERR_BOOT_FW_CRC;

  logPrintf("[  ] boot : slot%d seq %u, %d B crc 0x%04X\n", index, (unsigned)meta.seq, (int)fw_size, crc);
  *p_crc = crc;
  return OK;
}

bool bootConfirmFirm(void)
{
  boot_slot_info_t head;
  int8_t           slot = bootGetFirmSlot();
  bool             ret  = true;


  if (slot >= 0 && bootReadHead(bootGetSlotAddr((uint8_t)slot), &head) == true && head.confirmed != true)
  {
    ret = bootWriteMark(bootGetSlotAddr((uint8_t)slot) + BOOT_SLOT_CONFIRM_OFFSET, BOOT_SLOT_CONFIRM_MAGIC);
    logPrintf("[%s] boot : slot%d seq %u confirmed\n", ret ? "  " : "E_", slot, (unsigned)head.seq);
  }
  resetConfirmBoot();
  return ret;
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


  if (args->argc == 1 && args->isStr(0, "slot"))
  {
    cliPrintSlots();
    cliPrintf("write     : %d\n", bootGetWriteSlot());
    ret = true;
  }

  if (ret == false)
  {
    cliPrintf("boot slot\n");
  }
}
#endif
