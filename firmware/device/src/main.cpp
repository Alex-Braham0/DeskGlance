#include <esp_random.h>
#include <esp_mac.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include <time.h>
#include <algorithm>
#ifdef TRIAL
#include <esp_partition.h>
#include <map>
#endif
#include "about.h"
#include "claude.h"
#include "design.h"
#include "hardware.h"
#ifdef VIRTUAL_CLOCK
#include "faulty.h"
#else
using Integration = ms::Claude;
using Look = Design;
#endif

static int64_t started = 0;  // the chip's own count may carry on through a restart
ms::Millis now() { return (esp_timer_get_time() - started) / 1000; }
uint32_t frameMs = 0, slowestMs = 0;

static SemaphoreHandle_t mutex;
Lock::Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
Lock::~Lock() { xSemaphoreGive(mutex); }

class Hardware : public ms::Platform {
 public:
#ifdef TRIAL
  // Kept in memory and forgotten at the end: the settings area belongs to the original program
  void begin() {}
  std::string load(const char* key) override { auto it = kept_.find(key); return it == kept_.end() ? "" : it->second; }
  bool save(const char* key, const std::string& v) override { kept_[key] = v; return true; }
#else
  void begin() { nvs_open("deskglance", NVS_READWRITE, &store_); }
  std::string load(const char* key) override {
    size_t n = 0;
    if (nvs_get_str(store_, key, nullptr, &n) != ESP_OK || !n) return "";
    std::string s(n, 0);
    nvs_get_str(store_, key, &s[0], &n);
    s.resize(n - 1);
    return s;
  }
  bool save(const char* key, const std::string& v) override { return nvs_set_str(store_, key, v.c_str()) == ESP_OK && nvs_commit(store_) == ESP_OK; }
#endif
  void random(uint8_t* out, size_t n) override { esp_fill_random(out, n); }  // truly random while Wi-Fi is on, and it always is
  int minuteOfDay() override {
    time_t t = time(nullptr);
    if (t < 1700000000) return -1;  // not set from the internet yet
    tm local;
    localtime_r(&t, &local);
    return local.tm_hour * 60 + local.tm_min;
  }
  std::string id() override {
    uint8_t m[6];
    esp_read_mac(m, ESP_MAC_WIFI_STA);
    char s[8];
    snprintf(s, sizeof s, "%02x%02x%02x", m[3], m[4], m[5]);
    return s;
  }
  std::string address() override { return wifi::address(); }

 private:
#ifdef TRIAL
  std::map<std::string, std::string> kept_;
#else
  nvs_handle_t store_ = 0;
#endif
};

static Hardware platform;
static_assert(Design::ROWS == panel::ROWS);

// While the Wi-Fi needs someone, that comes before anything else.
static bool showWifi(ms::Show& s) {
  if (wifi::trying()) { s.title = "Joining Wi-Fi"; s.note = "This takes a few seconds"; return true; }
  if (wifi::setupOpen() && !wifi::online()) {
    s.title = *wifi::problem() ? wifi::problem() : "Wi-Fi setup";
    s.note = "On your phone, join\n" + wifi::setupName() + "\nthen open\n" + wifi::address();
    return true;
  }
  return false;
}

// Claude's part decides what to show, except before there is any Claude to talk about.
static ms::Show show(const Integration& claude, const ms::Device& device) {
  ms::Show s;
  if (showWifi(s)) return s;
#ifdef TRIAL
  if (update::home != update::Home::Next) { s.title = "No way back"; s.note = "Don't unplug it.\nOpen " + wifi::address(); return s; }
#endif
  s = claude.show();
  if (s.layout != ms::Show::Layout::Message || !s.note.empty()) return s;
  int n = device.computers();
  std::string many = std::to_string(n) + (n == 1 ? " computer" : " computers");
  if (wifi::online()) { s.computers = n; s.brief = many; }
  if (update::undone) { s.title = "Update undone"; s.occasion = ms::Show::Occasion::None; s.note = "The new version failed,\nso the old one is back.\n" + wifi::address(); }
  else if (!wifi::online()) s.note = "Looking for Wi-Fi";
  else s.note = n == 0 ? "Open " + wifi::address() : many + " connected";
  return s;
}

// This version keeps crashing, and there is none to go back to. Only what an upload needs runs here, for as long as it takes.
[[noreturn]] static void rescue() {
  static ms::Door door{platform};
  door.begin();
  web::beginRescue(door, DESIGN_PAGE);
  for (std::string shown;;) {
    esp_task_wdt_reset();
    wifi::loop();
    update::loop();
    ms::Show s;
    if (!showWifi(s)) {
      s.title = "This version\nkeeps crashing";
      s.note = wifi::online() ? "To replace it, open\n" + wifi::address() : "Looking for Wi-Fi";
    }
#ifdef VIRTUAL_CLOCK
    tell(s);
#endif
    if (update::rescue == 1 && shown != s.title + s.note) {
      plain(s.title, s.note);
      if (shown.empty()) panel::brightness(80);
      shown = s.title + s.note;
    }
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

[[noreturn]] static void normal() {
  // Made here and not earlier, so that a crash while making them is counted, and rescue mode never makes them
  static Integration claude;
  static ms::Device device{platform, claude, DESIGN_PAGE};
  static Look design;
  device.begin();
  web::begin(device, DESIGN_PAGE);
  design.begin(true, ABOUT.integrationName);
  int light = -1;
  constexpr ms::Millis FRAME = 50;
  for (ms::Millis due = now();;) {
    esp_task_wdt_reset();
    wifi::loop();
    update::loop();
    ms::Show s;
    int want;
    ms::Millis t = now();
    {
      Lock l;
      static std::string zone;
      if (zone != device.timezone()) { zone = device.timezone(); setenv("TZ", zone.c_str(), 1); tzset(); }
      bool dim = claude.update(t).dim;
      s = show(claude, device);
      want = dim ? std::min(device.brightness(), 10) : device.brightness();
    }
#ifdef VIRTUAL_CLOCK
    tell(s);
#endif
    const int64_t from = esp_timer_get_time();
    design.frame(s, t);
    for (int top = 0; top < panel::WIDTH; top += panel::ROWS) {
      Design::Part part = design.draw(panel::buffer(), top, light < 0);
      if (part.to > part.from) panel::send(top, part.from, part.to);
    }
    const uint32_t took = (esp_timer_get_time() - from) / 1000;
    frameMs = frameMs ? (frameMs * 15 + took + 8) / 16 : took;
    slowestMs = std::max(slowestMs, took);
    if (want != light) panel::brightness(light = want);
    due = std::max(due + FRAME, now());
    int left = int(due - now());  // below zero when a picture took too long. As a number of ticks that would mean sleeping for weeks
    vTaskDelay(left > 0 ? std::max<TickType_t>(1, pdMS_TO_TICKS(left)) : 1);  // always a rest, or the chip's own checks think it is stuck
  }
}

#ifdef TRIAL
// Read-only, so that the chip refuses every write to the area shared with the original program, whoever asks. Damaged or full, it
// stays as it is: the library would otherwise tidy it up. Only the Wi-Fi details are read from it
static void openSettings() {
  static esp_partition_t area;
  const esp_partition_t* found = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, NVS_DEFAULT_PART_NAME);
  if (!found) return;
  area = *found;
  area.readonly = true;
  nvs_flash_init_partition_ptr(&area);
}
#endif

extern "C" void app_main() {
  started = esp_timer_get_time();
#ifdef TRIAL
  update::homeFirst();
#endif
  mutex = xSemaphoreCreateMutex();
#ifdef TRIAL
  openSettings();
#else
  esp_err_t e = nvs_flash_init();
  // The factory's program shares this storage. Start afresh if it is damaged, or too full for ours: that only costs setting up Wi-Fi
  nvs_stats_t space = {};
  if (e == ESP_OK) nvs_get_stats(nullptr, &space);
  nvs_handle_t ours;
  bool first = nvs_open("deskglance", NVS_READONLY, &ours) != ESP_OK;
  if (!first) nvs_close(ours);
  if (e != ESP_OK || (first && space.available_entries < 60)) {
    nvs_flash_deinit();
    nvs_flash_erase();
    nvs_flash_init();
  }
#endif
  bool setup = update::begin();
  esp_task_wdt_add(nullptr);  // from here on, getting stuck counts as a crash
  if (update::rescue < 2) panel::begin();
  wifi::begin(setup);
  platform.begin();
  if (setup) ms::Door(platform).forgetPassword();  // off and on 4 times is also the way back in after forgetting it
  if (update::rescue) rescue();
  normal();
}
