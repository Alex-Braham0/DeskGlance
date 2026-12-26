#include <bootloader_common.h>
#include <esp_app_desc.h>
#include <esp_app_format.h>
#include <esp_attr.h>
#include <esp_flash.h>
#include <esp_flash_partitions.h>
#include <esp_image_format.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <mbedtls/sha256.h>
#include <nvs.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include "about.h"
#include "assets.h"
#include "installer.h"

// The whole trick: the new layout's second slot begins exactly where the factory program's files begin. So the chosen firmware
// goes straight to its final place while everything else stays as it was, and then only the 4 KB table is rewritten.
//
// The price: those files aren't only photos. They are the factory program's own web pages, fonts and pictures, and it stops
// before starting Wi-Fi if it can't open them. So from the first byte of a file there is NO way back, and starting the factory
// program would leave a screen only a cable can save. That broke a real one on 2026-12-26. See docs/HARDWARE.md.
namespace change {

constexpr uint32_t TABLE = 0x8000, SECTOR = 0x1000, SLOT_1 = 0x10000, FACTORY_SLOT_2 = 0xD0000, SLOT_2 = 0x190000, SLOT_SIZE = 0x180000;
constexpr ms::Millis UNUSED = 10 * 60000;

struct Area { uint8_t type, subtype; uint32_t at, size; };
constexpr uint8_t ANY = 0xFF;
constexpr Area FACTORY[] = {{1, 2, 0x9000, 0x5000}, {1, 0, 0xE000, 0x2000}, {0, 0x10, SLOT_1, 0xC0000}, {0, 0x11, FACTORY_SLOT_2, 0xC0000}, {1, ANY, SLOT_2, 0x270000}};
constexpr Area NEW[] = {{1, 2, 0x9000, 0x5000}, {1, 0, 0xE000, 0x2000}, {0, 0x10, SLOT_1, SLOT_SIZE}, {0, 0x11, SLOT_2, SLOT_SIZE}, {1, ANY, 0x310000, 0xF0000}};

static Layout found = Layout::Other;
static volatile Phase doing = Phase::Idle;
static volatile int done = 0;
static volatile uint32_t usedAt = 0;
static volatile bool wantInstall = false, wantLeave = false;
static File waiting;
static nvs_handle_t notes = 0;

// Crashes are counted here and in storage, as either could be damaged
constexpr uint32_t MARK = 0x4D53494E;
static __NOINIT_ATTR uint32_t mark, crashes;

static int note(const char* key) { int32_t v = 0; nvs_get_i32(notes, key, &v); return v; }
static void note(const char* key, int v) { if (note(key) != v) { nvs_set_i32(notes, key, v); nvs_commit(notes); } }
static void forgetNotes() { nvs_erase_all(notes); nvs_commit(notes); }  // only ours: the factory's are kept apart by name

// --- What is there now

template <int N> static bool matches(const esp_partition_info_t* t, int count, const Area (&want)[N]) {
  if (count != N) return false;
  for (int i = 0; i < N; i++) {
    const Area& w = want[i];
    if (t[i].type != w.type || (w.subtype != ANY && t[i].subtype != w.subtype) || t[i].pos.offset != w.at || t[i].pos.size != w.size || t[i].flags) return false;
  }
  return true;
}

static Layout look() {
  std::unique_ptr<uint8_t[]> t(new uint8_t[ESP_PARTITION_TABLE_MAX_LEN]);
  auto* list = reinterpret_cast<const esp_partition_info_t*>(t.get());
  uint32_t flash = 0;
  int count = 0;
  if (esp_flash_get_physical_size(nullptr, &flash) != ESP_OK || flash != 0x400000) return Layout::Other;
  if (esp_flash_read(nullptr, t.get(), TABLE, ESP_PARTITION_TABLE_MAX_LEN) != ESP_OK) return Layout::Other;
  if (esp_partition_table_verify(list, false, &count) != ESP_OK) return Layout::Other;
  uint32_t here = esp_ota_get_running_partition()->address;
  if (matches(list, count, FACTORY) && (here == SLOT_1 || here == FACTORY_SLOT_2)) return Layout::Factory;
  if (matches(list, count, NEW) && (here == SLOT_1 || here == SLOT_2)) return Layout::New;
  return Layout::Other;
}

static const esp_partition_t* other() { return esp_ota_get_next_update_partition(nullptr); }

static bool whole(uint32_t at, uint32_t size, size_t exactly = 0) {
  esp_partition_pos_t where = {at, size};
  esp_image_metadata_t about = {};
  return esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &where, &about) == ESP_OK && (!exactly || about.image_len == exactly);
}

// Is there a program to go back to? Worked out at the start, and again once an upload has gone over it
static bool back = false;
// Are the factory program's own files still there? A file system it can open has its name at the start of the first two sectors,
// and the first of them is the first thing a file from us wipes
static bool factoryFiles() {
  for (uint32_t at : {SLOT_2, SLOT_2 + SECTOR}) {
    char name[8];
    if (esp_flash_read(nullptr, name, at + 8, sizeof name) != ESP_OK || memcmp(name, "littlefs", sizeof name)) return false;
  }
  return true;
}

static bool lookBack() {
  const esp_partition_t* o = other();
  if (!o || !whole(o->address, o->size)) return false;
  if (found == Layout::Factory && !factoryFiles()) return false;
  // The factory program expects its own layout, so in the new one only our own firmware will do
  char start[ms::ABOUT_AT + sizeof(ms::About)];
  return found != Layout::New || (esp_flash_read(nullptr, start, o->address, sizeof start) == ESP_OK && ms::isOurs(start));
}

#ifdef REHEARSAL
// A rehearsal never needs to start twice. So before anything that could go wrong, name the earlier program as the next to
// start: a crash, a freeze, a power dip or pulling the plug then all lead back to it, with nothing left to count or decide
bool homeFirst() {
  found = look();
  bool ok = lookBack() && esp_ota_set_boot_partition(other()) == ESP_OK;
  if (ok) step("home");
  return ok;
}
#endif

Layout layout() { return found; }
Phase phase() { return doing; }
int percent() { return done; }
const File& file() { return waiting; }
bool canLeave() { return back; }
void used() { usedAt = uint32_t(now()); }

// In a layout we don't know nothing may change, unless there is nothing to go back to: then this is the only way out
bool canTake() {
#ifdef REHEARSAL
  if (found == Layout::Factory) return false;  // it promises a way back, and taking a file would end that
#endif
  return found != Layout::Other || (!back && other());
}
static uint32_t target() { return found == Layout::Factory ? SLOT_2 : other()->address; }
size_t room() { return !canTake() ? 0 : found == Layout::Factory ? SLOT_SIZE : other()->size; }

// --- Taking a file

static mbedtls_sha256_context sum;
static size_t total = 0, written = 0;

static std::string hex(const uint8_t* b) {
  std::string s;
  for (int i = 0; i < 32; i++) for (int v : {b[i] >> 4, b[i] & 15}) s += "0123456789abcdef"[v];
  return s;
}

const char* start(const uint8_t* first, size_t size, size_t all) {
#ifdef REHEARSAL
  if (found == Layout::Factory) return "This is a rehearsal, so it takes no files: the original program couldn't run afterwards. Nothing has changed.";
#endif
  if (!canTake()) return "This screen's storage isn't laid out as expected, so nothing was changed.";
  if (doing == Phase::Changing || doing == Phase::Leaving) return "The screen is about to restart.";
  if (all > room()) return "That file is too big for this screen. Nothing has changed.";
  esp_image_header_t image;
  esp_app_desc_t about;
  constexpr size_t AT = sizeof image + sizeof(esp_image_segment_header_t);
  if (size < ms::ABOUT_AT + sizeof(ms::About)) return "That isn't a program for this screen. Nothing has changed.";
  memcpy(&image, first, sizeof image);
  memcpy(&about, first + AT, sizeof about);
  if (image.magic != ESP_IMAGE_HEADER_MAGIC) return "That isn't a program for this screen. Nothing has changed.";
  if (image.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) return "That program is for a different kind of chip. Nothing has changed.";
  if (about.magic_word != ESP_APP_DESC_MAGIC_WORD) return "That file is for installing with a cable. Choose the update file. Nothing has changed.";
  waiting = {};
  waiting.size = all;
  waiting.ours = ms::isOurs(reinterpret_cast<const char*>(first));
  waiting.version.assign(about.version, strnlen(about.version, sizeof about.version));
  back = false;  // the file goes over the program we could have gone back to, or over the files it can't run without
  total = all;
  written = 0;
  done = 0;
  doing = Phase::Receiving;
  mbedtls_sha256_init(&sum);
  mbedtls_sha256_starts(&sum, 0);
  step("receiving");
  return nullptr;
}

const char* write(const uint8_t* data, size_t size) {
  const char* wrong = "The screen couldn't save the file. It hasn't been installed.";
  if (written + size > total) return wrong;
  mbedtls_sha256_update(&sum, data, size);
  uint32_t base = target();
  for (uint32_t s = (written + SECTOR - 1) / SECTOR * SECTOR; s < written + size; s += SECTOR)  // each sector is cleared as it is reached
    if (esp_flash_erase_region(nullptr, base + s, SECTOR) != ESP_OK) return wrong;
  if (esp_flash_write(nullptr, data, base + written, size) != ESP_OK) return wrong;
  written += size;
  done = int(written * 100 / total);
  used();
  return nullptr;
}

void stopped() {
  waiting = {};
  doing = Phase::Idle;
  mbedtls_sha256_free(&sum);
}

// [Open] Signing. If files are to be signed by us, this is where the installer would check it: the whole file is in place
// and has been read back, and nothing has been changed yet. The signature would come with the upload, beside its fingerprint,
// so the files themselves stay the same. The key would have to be built in from the first installer we publish.
static const char* unsigned_(const uint8_t* /*sha256*/) { return nullptr; }

const char* finish(const std::string& expected) {
  doing = Phase::Checking;
  uint8_t sent[32], kept[32];
  mbedtls_sha256_finish(&sum, sent);
  const char* wrong = nullptr;
  if (!expected.empty() && expected != hex(sent)) wrong = "The file didn't arrive as the list describes it. It hasn't been installed.";
  if (!wrong) {
    std::unique_ptr<uint8_t[]> part(new uint8_t[1024]);
    mbedtls_sha256_starts(&sum, 0);
    for (size_t at = 0; at < total && !wrong; at += 1024) {
      size_t n = std::min<size_t>(1024, total - at);
      if (esp_flash_read(nullptr, part.get(), target() + at, n) != ESP_OK) wrong = "The screen couldn't read the file back. It hasn't been installed.";
      mbedtls_sha256_update(&sum, part.get(), n);
      if (at % 65536 == 0) vTaskDelay(1);
    }
    mbedtls_sha256_finish(&sum, kept);
    if (!wrong && memcmp(sent, kept, 32)) wrong = "The screen didn't save the file correctly. It hasn't been installed.";
  }
  if (!wrong && !whole(target(), room(), total)) wrong = "That file is damaged. It hasn't been installed.";
  if (!wrong) wrong = unsigned_(sent);
  if (wrong) { stopped(); return wrong; }
  mbedtls_sha256_free(&sum);
  waiting.sha256 = hex(sent);
  waiting.ready = true;
  used();
  doing = Phase::Ready;
  step("ready");
  return nullptr;
}

// --- The change itself

const char* install(const std::string& sha256, bool anyway) {
  if (doing != Phase::Ready || !waiting.ready || sha256 != waiting.sha256) return "That file isn't on the screen any more. Send it again.";
  if (!waiting.ours && !anyway) return "That file isn't a DeskGlance version for this screen.";
  if (look() != found) return "The screen's storage has changed since it started. Nothing was installed.";
  if (!whole(target(), room(), waiting.size)) return "The saved file no longer reads correctly. Send it again.";
  doing = Phase::Changing;
  wantInstall = true;  // the main loop does it, once the page has had its answer
  return nullptr;
}

const char* leave() {
  if (doing == Phase::Changing || doing == Phase::Leaving) return "The screen is already restarting.";
  if (!back) return "There is no earlier program to go back to.";
  doing = Phase::Leaving;
  wantLeave = true;
  return nullptr;
}

static void goBack() {
  if (!lookBack()) { back = false; doing = Phase::Idle; return; }  // looked at again, here, whoever asked: there is no second chance
  doing = Phase::Leaving;
  forgetNotes();
  if (esp_ota_set_boot_partition(other()) != ESP_OK) { back = false; doing = Phase::Idle; return; }
  step("leaving");
  esp_restart();
}

#ifndef REHEARSAL
static bool put(const uint8_t* table, size_t size) {
  if (esp_flash_erase_region(nullptr, TABLE, SECTOR) != ESP_OK) return false;
  step("erased");
#ifdef VIRTUAL
  esp_flash_write(nullptr, table, TABLE, 100);  // so that the test can stop in the middle
  step("half");
  esp_flash_write(nullptr, table + 100, TABLE + 100, size - 100);
#else
  if (esp_flash_write(nullptr, table, TABLE, size) != ESP_OK) return false;
#endif
  std::unique_ptr<uint8_t[]> read(new uint8_t[size]);
  return esp_flash_read(nullptr, read.get(), TABLE, size) == ESP_OK && !memcmp(read.get(), table, size);
}

// Power must not be lost in here. It takes well under a second
static void changeTable() {
  constexpr size_t OLD = ESP_PARTITION_TABLE_MAX_LEN;
  static uint8_t next[sizeof NEW_TABLE];
  memcpy(next, NEW_TABLE, sizeof next);
  std::unique_ptr<uint8_t[]> before(new uint8_t[OLD]);
  if (esp_flash_read(nullptr, before.get(), TABLE, OLD) != ESP_OK) return;
  for (;;) {  // never give up with neither table in place: only a cable could help after that
    for (int i = 0; i < 5; i++) { esp_task_wdt_reset(); if (put(next, sizeof next)) return; }
    for (int i = 0; i < 5; i++) { esp_task_wdt_reset(); if (put(before.get(), OLD)) return; }
  }
}
#endif

static void installNow() {
  step("confirmed");
  if (found != Layout::Factory) {  // the layout is already right, or not ours to touch: this is an ordinary update
    wifi::finish();
    forgetNotes();
    esp_ota_set_boot_partition(other());
    step("switched");
    esp_restart();
  }
  const esp_partition_t* here = esp_ota_get_running_partition();
#ifdef REHEARSAL
  (void)here;  // never reached: it takes no files in this layout
#else
  wifi::finish();
  // Start-up code that does trials would otherwise count the coming restart as our failure
  esp_ota_img_states_t state;
  if (esp_ota_get_state_partition(here, &state) == ESP_OK && state == ESP_OTA_IMG_PENDING_VERIFY) esp_ota_mark_app_valid_cancel_rollback();
  // The setting that says which slot starts must already name ours, because the change turns "slot 2" into the new firmware
  if (esp_ota_get_boot_partition() != here && esp_ota_set_boot_partition(here) != ESP_OK) esp_restart();
  forgetNotes();
  if (here->address == SLOT_1) note("finish", 1);  // we stay in slot 1: begin() then points the box at slot 2
  step("noted");
  if (look() == Layout::Factory && whole(SLOT_2, SLOT_SIZE, waiting.size)) changeTable();
  step("changed");
  esp_restart();
#endif
}

void begin() {
  if (nvs_open("installer", NVS_READWRITE, &notes) != ESP_OK) notes = 0;
  esp_reset_reason_t why = esp_reset_reason();
  bool crash = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
  if (mark != MARK || !crash) { mark = MARK; crashes = 0; }
  crashes += crash;
  int row = crash ? std::max(note("crashes") + 1, int(crashes)) : 0;
  note("crashes", row);

  found = look();
  if (found == Layout::New && note("finish")) {
    const esp_partition_t* o = other();
    bool ok = o && o->address == SLOT_2 && esp_ota_set_boot_partition(o) == ESP_OK;  // it checks the whole program first
    step("finishing");
    forgetNotes();
    if (ok) esp_restart();
  }
  back = lookBack();
  if (row >= 3 && back) goBack();
}

void loop() {
  if (wantInstall || wantLeave) {
    static ms::Millis since = now();
    if (now() - since < 800) return;  // the page's answer is still on its way
    if (wantInstall) installNow(); else goBack();
    wantInstall = false;
    wantLeave = false;
    return;
  }
#ifdef VIRTUAL
  ms::Millis unused = fault("unused") ? 20000 : UNUSED;
#else
  ms::Millis unused = UNUSED;
#endif
  bool idle = doing == Phase::Idle || doing == Phase::Ready;
  if (idle && back && found != Layout::New && uint32_t(now()) - usedAt > uint32_t(unused)) goBack();
}

}  // namespace change
