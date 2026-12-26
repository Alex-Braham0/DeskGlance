#include <esp_app_desc.h>
#include <esp_attr.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <nvs.h>
#include <algorithm>
#include <cstring>
#include "about.h"
#include "hardware.h"

// A new version is on trial until it has joined the Wi-Fi and its own page answers, because the page is
// the only way to fix a bad one. If it can't manage that, or keeps crashing, the previous one comes back.
// An update sent through the page also approves it, since that shows the page works.
namespace update {

bool undone = false;
int rescue = 0;
static int crashes = 0;
static nvs_handle_t store;
static bool trial = false, settled = false, stuck = false;
static ms::Millis onlineAt = -1, checkedAt = 0;

static int count(const char* key) { int32_t v = 0; nvs_get_i32(store, key, &v); return v; }
static void count(const char* key, int v) { if (count(key) != v) { nvs_set_i32(store, key, v); nvs_commit(store); } }

// Crashes are also counted in memory that survives a restart, in case storage is full or damaged.
constexpr uint32_t MARK = 0x4D534352;
static __NOINIT_ATTR uint32_t mark, crashesSeen;

#ifdef VIRTUAL_CLOCK
constexpr ms::Millis LONELY = 60000;
#else
constexpr ms::Millis LONELY = 30 * 60000;  // on trial, with no Wi-Fi and nobody using the setup page
#endif

static int running() { return esp_ota_get_running_partition()->subtype; }

// Is a DeskGlance version in the other slot? After a first install it holds the factory's program, which doesn't expect the
// new storage layout, or what is left of our installer. Neither may ever start again.
static const esp_partition_t* returnable() {
  const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
  char start[ms::ABOUT_AT + sizeof(ms::About)];
  if (!other || esp_partition_read(other, 0, start, sizeof start) != ESP_OK || !ms::isOurs(start)) return nullptr;
  ms::About about;
  memcpy(&about, start + ms::ABOUT_AT, sizeof about);
  return strncmp(about.integration, "installer", sizeof about.integration) ? other : nullptr;
}

#ifdef TRIAL
Home home = Home::Unsure;

// Before anything that could go wrong. A crash, a freeze, a power dip or pulling the plug then all lead back to the original
// program, with nothing to count or decide. The same as in ../../installer/src/change.cpp
bool homeFirst() {
  constexpr uint32_t FACTORY_SLOT = 0xC0000;
  const esp_partition_t* other = esp_ota_get_next_update_partition(nullptr);
  if (!other || (other->size > FACTORY_SLOT && !returnable())) { home = Home::None; return false; }  // the factory's program can't live in our own layout
  for (int i = 0; i < 3; i++) {
    esp_err_t e = esp_ota_set_boot_partition(other);  // it checks the whole program first
    home = e == ESP_OK ? Home::Next : e == ESP_ERR_OTA_VALIDATE_FAILED ? Home::None : Home::Unsure;
    if (e == ESP_OK) return true;
  }
  return false;
}
#endif

const char* previous() {
#ifdef TRIAL
  if (home != Home::None) return "This is a trial. Unplug the screen for 10 seconds to go back to the original program.";
#endif
  const esp_partition_t* other = returnable();
  if (!other || esp_ota_set_boot_partition(other) != ESP_OK) return "There is no previous DeskGlance version to go back to.";  // it checks the whole program first
  count("trying", 0);
  return nullptr;
}

void installed(int slot) { count("trying", slot); }

// Tells versions apart, not only slots: another program may have put this one where an approved one used to be.
static int fingerprint(const esp_app_desc_t& about, int slot) {
  int32_t v;
  memcpy(&v, about.app_elf_sha256, sizeof v);
  return v ^ slot;
}
static int fingerprint() { return fingerprint(*esp_app_get_description(), running()); }

// Which version failed last in each slot. Two bad ones would otherwise take turns for ever, and never take an upload.
static const char* failed(int slot) { return slot & 1 ? "failed1" : "failed0"; }

// The version to go back to by ourselves. A person may still choose one that failed
static const esp_partition_t* safe() {
  const esp_partition_t* other = returnable();
  esp_app_desc_t about;
  if (!other || esp_ota_get_partition_description(other, &about) != ESP_OK) return nullptr;
  return count(failed(other->subtype)) == fingerprint(about, other->subtype) ? nullptr : other;
}

// Returns only when there is nothing to go back to.
static void undo() {
  count(failed(running()), fingerprint());
  if (!safe() || previous()) return;
  count("crashes", 0);
  crashesSeen = 0;
  installed(running());
  esp_restart();
}

bool begin() {
#ifdef TRIAL
  // Any restart ends the trial, so there is nothing to count, approve or undo. With no way back, carry on as if storage were broken
  if (home == Home::Next) { settled = true; return false; }
#else
  nvs_open("update", NVS_READWRITE, &store);
#endif
  // The chip's own start-up code may undo a bad version before we ever hear of it, so compare slots
  int tried = count("trying");
  undone = tried && tried != running();
  if (undone) count("trying", 0);
  esp_reset_reason_t why = esp_reset_reason();
  bool power = why == ESP_RST_POWERON || why == ESP_RST_BROWNOUT;
  bool crash = why == ESP_RST_PANIC || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT || why == ESP_RST_CPU_LOCKUP;
  // Which version was last approved? Kept by us, as the factory's start-up code may not do trials.
  trial = count("approved") != fingerprint();
  if (mark != MARK || !crash) { mark = MARK; crashesSeen = 0; }
  crashesSeen += crash;
  crashes = crash ? std::max(count("crashes") + 1, int(crashesSeen)) : 0;
  int powers = power ? count("powers") + 1 : crash ? count("powers") : 0;  // a crash straight after must not hide that someone asked for setup
  count("crashes", crashes);
  count("powers", powers);
  // The count stays, so a crash in rescue mode leads back to it. Being switched off and on, or a new version, starts normally
  if (crashes >= 3) { undo(); rescue = crashes >= 6 ? 2 : 1; }
  // Coming back after a bad update puts even an approved version on the start-up code's own trial. Pass it now, or the next
  // power cut would bring the bad one back. The same when there is nothing safe to go back to, as that code doesn't look
  if (!trial || !safe()) esp_ota_mark_app_valid_cancel_rollback();
  return powers >= 4;
}

bool onTrial() { return trial && !settled && !rescue; }

void approve() {
  if (settled || rescue) return;
  count("approved", fingerprint());
  count("trying", 0);
  count("crashes", 0);
  count(failed(running()), 0);
  crashesSeen = 0;
  esp_ota_mark_app_valid_cancel_rollback();
  settled = true;
}

void loop() {
  ms::Millis t = now();
  if (t > 30000) count("powers", 0);
  if (rescue) {
    if (t > 60000 && crashes > 3) { count("crashes", 3); crashesSeen = crashes = 3; }
    return;
  }
  if (settled) return;
  if (!trial) {
    if (t > 60000) { count("crashes", 0); count(failed(running()), 0); crashesSeen = 0; settled = true; }
    return;
  }
  if (!wifi::online()) {
    onlineAt = -1;
    if (t - std::max<ms::Millis>(0, wifi::visitedAt()) > LONELY && !stuck) { stuck = true; undo(); }  // stuck: there was nothing to go back to
    return;
  }
  if (onlineAt < 0) onlineAt = t;
  if (t - onlineAt < 20000 || t - checkedAt < 10000) return;
  checkedAt = t;
  if (web::answers()) {
    approve();
  } else if (t - onlineAt > 120000) {
    undo();
    settled = true;  // nothing to go back to, so carry on
  }
}

}  // namespace update
