// Rewrites a stock-layout Shelly Gen4 flash (table at 0x10000) into ESPHome's
// default 8 MB layout. Runs from app_0 (0x20000). Every step before the last
// one can be interrupted and run again: the old bootloader and the old table
// stay intact until the new bootloader is written.
//
// If a check fails while the stock app in app_1 is still whole, the device goes
// back to Shelly OS. Once app_1 is overwritten, the only way is forward: any
// failure restarts and tries again.
//
// It can also be sent as an OTA update by an ESPHome that already runs in the
// stock layout (converted by another project). ESPHome must then run from app_1,
// so that this image lands in app_0. If a check fails, that ESPHome comes back.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "cJSON.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_bootloader_desc.h"
#include "esp_efuse.h"
#include "esp_flash.h"
#include "esp_flash_encrypt.h"
#include "esp_flash_partitions.h"
#include "esp_idf_version.h"
#include "esp_image_format.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_rom_crc.h"
#include "esp_secure_boot.h"
#include "esp_system.h"
#include "esp_task_wdt.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "hal/efuse_hal.h"
#include "nvs.h"
#include "nvs_flash.h"

#define SECTOR 0x1000u
#define FLASH_SIZE 0x800000u
#define OLD_APP0 0x20000u
#define OLD_APP1 0x400000u
#define OLD_APP_SIZE 0x300000u
#define OLD_OTADATA 0x11000u
#define NEW_TABLE 0x8000u
#define NEW_OTADATA 0x9000u
#define NEW_PHY 0xB000u
#define NEW_APP1 0x3D0000u
#define NEW_APP_SIZE 0x3C0000u
#define NEW_NVS 0x790000u
#define NEW_NVS_SIZE 0x70000u
#define FACTORY 0x7F0000u  // stock "shelly" partition, inside the new nvs
#define CALIB_JSON 0x7F1000u
#define CALIB_MAX 0x1000u
#define CALIB_NS "shelly_calib"

static const char *TAG = "convert";
extern const uint8_t boot_start[] asm("_binary_bootloader_bin_start"), boot_end[] asm("_binary_bootloader_bin_end");
extern const uint8_t table_start[] asm("_binary_partition_table_bin_start"), table_end[] asm("_binary_partition_table_bin_end");
extern const uint8_t app_start[] asm("_binary_app_bin_start"), app_end[] asm("_binary_app_bin_end");

static uint8_t buf[SECTOR], back[SECTOR];
static const char *const KEYS[] = {"voltage_scale", "current_scale", "apower_scale", "aenergy_scale"};
typedef struct { double v[4]; } calib_t;

// One sector at `addr` becomes src[0..len) padded with 0xFF. Skips a sector
// that is already right, so an interrupted run resumes quickly.
static bool put_sector(uint32_t addr, const uint8_t *src, size_t len) {
  memset(buf, 0xFF, SECTOR);
  if (len) memcpy(buf, src, len);
  for (int attempt = 0; attempt < 5; attempt++) {
    if (esp_flash_read(NULL, back, addr, SECTOR) == ESP_OK && !memcmp(buf, back, SECTOR)) return true;
    esp_err_t e = esp_flash_erase_region(NULL, addr, SECTOR);
    if (e == ESP_OK && len) e = esp_flash_write(NULL, buf, addr, SECTOR);
    if (e != ESP_OK) ESP_LOGW(TAG, "0x%06lx: %s", (unsigned long) addr, esp_err_to_name(e));
  }
  return esp_flash_read(NULL, back, addr, SECTOR) == ESP_OK && !memcmp(buf, back, SECTOR);
}

static bool put(uint32_t addr, const uint8_t *src, size_t len) {
  for (size_t o = 0; o < len; o += SECTOR) {
    if (!put_sector(addr + o, src + o, len - o < SECTOR ? len - o : SECTOR)) return false;
    if (o % 0x10000 == 0) vTaskDelay(1);
  }
  return true;
}

static bool blank(uint32_t addr, size_t len) {
  for (size_t o = 0; o < len; o += SECTOR) {
    if (!put_sector(addr + o, NULL, 0)) return false;
    if (o % 0x10000 == 0) vTaskDelay(1);
  }
  return true;
}

static bool read_calib_json(calib_t *c) {
  static char text[CALIB_MAX + 1];
  if (esp_flash_read(NULL, text, CALIB_JSON, CALIB_MAX) != ESP_OK || text[0] != '{') return false;
  for (size_t i = 0; i < CALIB_MAX; i++) if ((uint8_t) text[i] == 0xFF) text[i] = 0;
  cJSON *root = cJSON_Parse(text);
  cJSON *cal = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(root, "factory"), "calib");
  cJSON *scales = cJSON_GetObjectItemCaseSensitive(cal, "scales0");
  bool ok = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(cal, "done"));
  for (int i = 0; i < 4; i++) {
    cJSON *n = cJSON_GetObjectItemCaseSensitive(scales, KEYS[i]);
    ok = ok && cJSON_IsNumber(n) && isfinite(n->valuedouble) && n->valuedouble > 0;
    if (ok) c->v[i] = n->valuedouble;
  }
  cJSON_Delete(root);
  return ok;
}

// The new nvs is opened without its last 64 KB while the factory data is still
// there. NVS works page by page, so ESPHome can open the full size later.
static esp_partition_t nvs_part = {
    .type = ESP_PARTITION_TYPE_DATA, .subtype = ESP_PARTITION_SUBTYPE_DATA_NVS,
    .address = NEW_NVS, .size = FACTORY - NEW_NVS, .erase_size = SECTOR, .label = "newnvs"};

static bool calib_nvs(calib_t *c, bool write) {
#if FORCE_FAIL == 4
  return false;
#endif
  nvs_part.flash_chip = esp_flash_default_chip;
  if (nvs_flash_init_partition_ptr(&nvs_part) != ESP_OK) return false;
  nvs_handle_t h;
  bool ok = nvs_open_from_partition("newnvs", CALIB_NS, write ? NVS_READWRITE : NVS_READONLY, &h) == ESP_OK;
  if (ok) {
    size_t len = sizeof(*c);
    ok = write ? nvs_set_blob(h, "scales0", c, len) == ESP_OK && nvs_commit(h) == ESP_OK
               : nvs_get_blob(h, "scales0", c, &len) == ESP_OK && len == sizeof(*c);
    for (int i = 0; i < 4; i++) ok = ok && isfinite(c->v[i]) && c->v[i] > 0;
    nvs_close(h);
  }
  nvs_flash_deinit_partition("newnvs");
  return ok;
}

static bool image_len(uint32_t offset, uint32_t max, uint32_t *len) {
  esp_image_metadata_t m = {0};
  const esp_partition_pos_t pos = {.offset = offset, .size = max};
  if (esp_image_verify(ESP_IMAGE_VERIFY, &pos, &m) != ESP_OK) return false;
  *len = m.image_len;
  return true;
}

// Shelly boot state: 0x200 bytes at the start of each otadata sector.
#define BS_LEN 0x200u
static uint32_t rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static void wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }
static uint32_t bs_crc_head(const uint8_t *b) {
  static const uint8_t zero[4];
  return esp_rom_crc32_le(esp_rom_crc32_le(UINT32_MAX, b, 0x1C), zero, 4);
}
static bool bs_valid(const uint8_t *b) {
  return !memcmp(b + 8, "SH0S", 4) && rd32(b) != 0 && rd32(b) == rd32(b + 0xC) && rd32(b + 0x1C) == bs_crc_head(b) &&
         rd32(b + 0x1FC) == esp_rom_crc32_le(UINT32_MAX, b, 0x1FC);
}

// A boot state made from nothing, for the case where the installer lost power
// before writing its own. Slot 1 file system info as Shelly OS writes it.
static void bs_template(uint8_t *b) {
  memset(b, 0, BS_LEN);
  wr32(b, 2611090000u);
  b[4] = 0x11;
  memcpy(b + 8, "SH0S", 4);
  strcpy((char *) b + 0xB0, "LFS");
  strcpy((char *) b + 0xC0, "{\"bs\":4096,\"is\":128}");
}

// True if this image came by OTA from an ESPHome in the other slot: both slots
// then have an ESP-IDF otadata entry. After Shelly's installer there is none
// (its own boot state never passes the CRC check), or a single one that the
// bootloader makes by itself when it finds otadata blank.
static bool from_ota;

static bool sent_by_ota(void) {
  for (int slot = 0; slot < 2; slot++) {
    esp_ota_img_states_t state;
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_MIN + slot, NULL);
    if (!p || esp_ota_get_state_partition(p, &state) != ESP_OK) return false;
  }
  return true;
}

// Back to the ESPHome in the other slot. Returns only if that is not possible.
static void return_to_esphome(void) {
  uint32_t len;
  const esp_partition_t *run = esp_ota_get_running_partition();
  if (!run || !image_len(run->address == OLD_APP0 ? OLD_APP1 : OLD_APP0, OLD_APP_SIZE, &len)) return;
  ESP_LOGW(TAG, "RETURN: back to the previous ESPHome, restarting");
  vTaskDelay(pdMS_TO_TICKS(50));
  esp_ota_mark_app_invalid_rollback_and_reboot();
}

// Back to the stock app in app_1. Returns only if that is not possible.
static void return_to_stock(void) {
  static uint8_t bs[BS_LEN], other[BS_LEN];
  uint32_t len;
  const esp_partition_t *run = esp_ota_get_running_partition();
  if (!run || run->address != OLD_APP0 || !image_len(OLD_APP1, OLD_APP_SIZE, &len)) return;
  if (esp_flash_read(NULL, bs, OLD_OTADATA, BS_LEN) != ESP_OK ||
      esp_flash_read(NULL, other, OLD_OTADATA + SECTOR, BS_LEN) != ESP_OK)
    return;
  uint32_t first = OLD_OTADATA + SECTOR, second = OLD_OTADATA;  // rewrite the copy in use last
  if (!bs_valid(bs) || (bs_valid(other) && rd32(other) > rd32(bs))) {
    memcpy(bs, other, BS_LEN);
    first = OLD_OTADATA;
    second = OLD_OTADATA + SECTOR;
  }
  if (!bs_valid(bs)) {
    ESP_LOGW(TAG, "no Shelly boot state, making one");
    bs_template(bs);
  }
  uint32_t seq = rd32(bs) + 1;
  wr32(bs, seq);
  wr32(bs + 0xC, seq);
  // Bytes the Shelly loader 1.0.3 itself writes for "as 1 rs 0 ba 0 mfs 0 c 1".
  bs[0x1D0] = 0x11;  // high nibble: active slot, bit 1: mfs, bit 0: committed
  bs[0x1D1] = 0x00;  // low nibble: reserve slot
  wr32(bs + 0x1C, bs_crc_head(bs));
  wr32(bs + 0x1FC, esp_rom_crc32_le(UINT32_MAX, bs, 0x1FC));
  if (!put_sector(first, bs, BS_LEN) || !put_sector(second, bs, BS_LEN)) return;
  // Clear our own image header (bits only go 1 -> 0, no erase): the bootloader
  // finds no ESP-IDF otadata, skips app_0 and starts app_1, at every boot.
  static const uint8_t zero[16];
  uint8_t head[16];
  if (esp_flash_write(NULL, zero, OLD_APP0, sizeof zero) != ESP_OK ||
      esp_flash_read(NULL, head, OLD_APP0, sizeof head) != ESP_OK || head[0] == 0xE9)
    return;
  ESP_LOGW(TAG, "RETURN: Shelly OS restored in slot 1, restarting");
  vTaskDelay(pdMS_TO_TICKS(50));
  esp_restart();
}

static void go_back(void) {
  if (from_ota) return_to_esphome();
  else return_to_stock();
}

static void __attribute__((noreturn)) fail(const char *why) {
  ESP_LOGE(TAG, "FAILED: %s", why);
  go_back();
  ESP_LOGE(TAG, "no way back, trying again in 10 s");
  vTaskDelay(pdMS_TO_TICKS(10000));
  esp_restart();
}
// A crash or a hang (task watchdog) must not loop forever: after 3 in a row, go
// back to the previous firmware if it is still there. The count lives in RTC
// memory, which survives these resets but not a power loss.
#define CRASH_MAGIC 0x43524153u
static RTC_NOINIT_ATTR struct { uint32_t magic, count; } crashes;

static void check_crash_loop(void) {
  esp_reset_reason_t why = esp_reset_reason();
  bool crashed = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
  if (!crashed || crashes.magic != CRASH_MAGIC) crashes.count = 0;
  crashes.magic = CRASH_MAGIC;
  if (crashed) crashes.count++;
  if (crashes.count < 3) return;
  ESP_LOGE(TAG, "%lu crashes in a row", (unsigned long) crashes.count);
  go_back();
}

#define REQUIRE(c) do { if (!(c)) fail(#c); } while (0)

// The table must be exactly the layout this code writes to.
static bool table_as_expected(const esp_partition_info_t *t) {
  static const struct { uint8_t type, sub; uint32_t off, size; } want[] = {
      {PART_TYPE_DATA, PART_SUBTYPE_DATA_OTA, NEW_OTADATA, 2 * SECTOR},
      {PART_TYPE_DATA, PART_SUBTYPE_DATA_RF, NEW_PHY, SECTOR},
      {PART_TYPE_APP, PART_SUBTYPE_OTA_FLAG, 0x10000, NEW_APP_SIZE},
      {PART_TYPE_APP, PART_SUBTYPE_OTA_FLAG + 1, NEW_APP1, NEW_APP_SIZE},
      {PART_TYPE_DATA, PART_SUBTYPE_DATA_WIFI, NEW_NVS, NEW_NVS_SIZE},
  };
  int n = 0;
  if (esp_partition_table_verify(t, true, &n) != ESP_OK || n != 5) return false;
  for (int i = 0; i < 5; i++)
    if (t[i].type != want[i].type || t[i].subtype != want[i].sub || t[i].pos.offset != want[i].off ||
        t[i].pos.size != want[i].size)
      return false;
  return true;
}

static bool runs_on_this_chip(const uint8_t *image) {
  esp_image_header_t h;
  memcpy(&h, image, sizeof h);
  unsigned rev = efuse_hal_chip_revision();
  return h.magic == ESP_IMAGE_HEADER_MAGIC && h.chip_id == ESP_CHIP_ID_ESP32C6 && rev >= h.min_chip_rev_full &&
         rev <= h.max_chip_rev_full;
}

void app_main(void) {
  const size_t boot_len = boot_end - boot_start, table_len = table_end - table_start, app_len = app_end - app_start;
  uint32_t size = 0, len = 0;

  from_ota = sent_by_ota();
  check_crash_loop();

#if FORCE_FAIL >= 6  // imitate Shelly OS: relay pad driven high and latched
  gpio_set_direction(GPIO_NUM_4, GPIO_MODE_OUTPUT);
  gpio_set_level(GPIO_NUM_4, 1);
  gpio_hold_en(GPIO_NUM_4);
#endif

  // 1. Checks. The only write is the probe at the end.
  const esp_partition_t *run = esp_ota_get_running_partition();
  REQUIRE(run && run->address == OLD_APP0);
  REQUIRE(!esp_efuse_is_flash_encryption_enabled());
  REQUIRE(!esp_secure_boot_enabled());
  REQUIRE(esp_flash_get_physical_size(NULL, &size) == ESP_OK && size == FLASH_SIZE);
  REQUIRE(boot_len > 0x1000 && boot_len <= NEW_TABLE && (boot_start[3] >> 4) == 3);  // 3 = 8 MB
  REQUIRE(app_len > 0x10000 && app_len <= NEW_APP_SIZE);
  REQUIRE(runs_on_this_chip(boot_start) && runs_on_this_chip(app_start));
  REQUIRE(table_len <= SECTOR);
  REQUIRE(table_as_expected((const esp_partition_info_t *) table_start));
  // Ours must be running, not Shelly's loader, which could switch slots. After an
  // OTA it is another ESP-IDF bootloader: it obeyed an ESP-IDF otadata.
  esp_bootloader_desc_t desc;
  REQUIRE(esp_ota_get_bootloader_description(NULL, &desc) == ESP_OK &&
          (from_ota || !strcmp(desc.idf_ver, IDF_VER)));
  // The running bootloader must not reach the area of the new table.
  REQUIRE(image_len(0, 0x10000, &len) && len <= NEW_TABLE);
  REQUIRE(image_len(OLD_APP0, OLD_APP_SIZE, &len));  // our own image, payloads included
  // Parsed here so that a crash on bad data still leads back to Shelly OS.
  calib_t want, got;
  bool found = read_calib_json(&want);
  // Prove that the low flash area can be written, in a sector nobody uses yet.
  static const uint8_t probe[] = "probe";
  REQUIRE(put_sector(NEW_PHY, probe, sizeof probe) && blank(NEW_PHY, SECTOR));
  REQUIRE(image_len(0, 0x10000, &len));
#if FORCE_FAIL == 1
  fail("forced, before app_1 is touched");
#elif FORCE_FAIL == 3
  abort();
#elif FORCE_FAIL == 5
  for (volatile int spin = 1; spin;) {}
#endif
  ESP_LOGI(TAG, "checks passed, old bootloader %lu bytes (ESP-IDF %s), sent by %s", (unsigned long) len, desc.idf_ver,
           from_ota ? "OTA" : "Shelly OS");
  // Until here any reset brings the previous ESPHome back. It is about to be
  // overwritten: the bootloader must keep starting this image instead.
  if (from_ota) {
    esp_ota_img_states_t state;
    REQUIRE(esp_ota_mark_app_valid_cancel_rollback() == ESP_OK);
    REQUIRE(esp_ota_get_state_partition(run, &state) == ESP_OK && state == ESP_OTA_IMG_VALID);
  }

  // 2. ESPHome into the new app1 (over the end of fs_0 and stock app_1).
  if (!put(NEW_APP1, app_start, app_len) || !image_len(NEW_APP1, NEW_APP_SIZE, &len)) fail("app write failed");
  ESP_LOGI(TAG, "app written and verified, %lu bytes", (unsigned long) len);
#if FORCE_FAIL == 2
  if (esp_reset_reason() != ESP_RST_SW) fail("forced, after app_1 is overwritten");
#endif

  // 3. Calibration: safe in the new nvs before its source is erased. From here
  // on, nothing about data that ESPHome can live without may stop the
  // conversion: neither an error nor (crash count) a crash in this block.
  bool kept = false;
  if (crashes.count >= 3) {
    ESP_LOGE(TAG, "crashing repeatedly, skipping the calibration");
    found = false;
  } else {
#if FORCE_FAIL == 8
    abort();
#endif
    kept = calib_nvs(&got, false);  // a complete earlier copy wins over the source
    if (found) ESP_LOGI(TAG, "calibration found: V %.3f I %.3f P %.3f E %.3f", want.v[0], want.v[1], want.v[2], want.v[3]);
    for (int attempt = 0; found && !kept && attempt < 3; attempt++)
      kept = blank(NEW_NVS, FACTORY - NEW_NVS) && calib_nvs(&want, true) && calib_nvs(&got, false) &&
             !memcmp(&want, &got, sizeof want);
  }
  if (kept) {
    ESP_LOGI(TAG, "calibration in the new nvs: V %.3f I %.3f P %.3f E %.3f", got.v[0], got.v[1], got.v[2], got.v[3]);
  } else {
    ESP_LOGW(TAG, "%s", found ? "calibration NOT copied, going on without it" : "no per-unit calibration");
    if (!blank(NEW_NVS, FACTORY - NEW_NVS)) ESP_LOGE(TAG, "nvs not fully erased, going on");
  }
  if (!blank(FACTORY, FLASH_SIZE - FACTORY)) ESP_LOGE(TAG, "factory data (keys) not fully erased, going on");

  // 4. New table and otadata (free space between old bootloader and old table).
  esp_ota_select_entry_t sel;
  memset(&sel, 0xFF, sizeof sel);
  sel.ota_seq = 2;
  sel.ota_state = ESP_OTA_IMG_VALID;
  sel.crc = esp_rom_crc32_le(UINT32_MAX, (const uint8_t *) &sel.ota_seq, 4);
  if (!put(NEW_TABLE, table_start, table_len) || !put(NEW_OTADATA, (const uint8_t *) &sel, sizeof sel))
    fail("table or otadata write failed");
  if (!blank(NEW_OTADATA + SECTOR, SECTOR) || !blank(NEW_PHY, SECTOR)) ESP_LOGE(TAG, "0xA000/0xB000 not erased, going on");
  ESP_LOGI(TAG, "table and otadata written");

  // 5. Point of no return. No watchdog may interrupt this write.
  esp_task_wdt_deinit();
  ESP_LOGW(TAG, "CRITICAL: writing bootloader, %u bytes", (unsigned) boot_len);
  int64_t t0 = esp_log_timestamp();
  while (!put(0, boot_start, boot_len) || !image_len(0, NEW_TABLE, &len)) {
    ESP_LOGE(TAG, "bootloader does not verify, writing again");
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  // Shelly OS latches its output pads (relay, LEDs) and the latch survives a
  // software reset: without this, ESPHome could not drive them until unplugged.
#if FORCE_FAIL != 6
  for (int pin = 0; pin <= 23; pin++) gpio_hold_dis(pin);
#endif
  ESP_LOGW(TAG, "DONE: bootloader verified in %d ms, restarting", (int) (esp_log_timestamp() - t0));
  vTaskDelay(pdMS_TO_TICKS(50));
  esp_restart();
}
