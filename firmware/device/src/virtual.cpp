// Stand-ins for the screen and Wi-Fi, used only in the simulated clock. Everything else is the real firmware.
// It can also misbehave on purpose, to test recovery: tests/virtual.py writes a fault's name into FAULT.
#include <esp_attr.h>
#include <esp_eth.h>
#include <esp_eth_netif_glue.h>
#include <esp_freertos_hooks.h>
#include <esp_rom_sys.h>
#include <esp_task_wdt.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <mdns.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include "about.h"
#include "claude.h"
#include "design.h"
#include "hardware.h"
#include "joining.h"

extern const volatile char FAULT[32];
const volatile char FAULT[32] = "DESKGLANCE-FAULT:none";
static bool fault(const char* name) {
  for (int i = 0;; i++) {
    if (FAULT[17 + i] != name[i]) return false;
    if (!name[i]) return true;
  }
}

// The simulated chip has no voltage sensor, and Espressif's start-up code waits for it for ever
extern "C" uint32_t __wrap_adc_hal_self_calibration() { return 0; }

// When the chip's own check for stuck programs restarts it, say which part was stuck and for how long
static volatile int64_t rested = 0, looped = 0;
extern "C" void esp_task_wdt_isr_user_handler() {
  int cpus = 0;
  esp_rom_printf("\nSTUCK");
  esp_task_wdt_print_triggered_tasks([](void*, const char* m) { esp_rom_printf("%s", m); }, nullptr, &cpus);
  int64_t t = esp_timer_get_time();
  esp_rom_printf(" | running %s, last rest %d ms ago, last frame %d ms ago\n", pcTaskGetName(nullptr), int((t - rested) / 1000), int((t - looped) / 1000));
}

// How much work each kind of picture is. With QEMU's -icount shift=0, one instruction takes exactly a nanosecond.
static void speed() {
  static const char* SCENES[] = {"ready", "one", "two", "three", "four", "seven", "needs you, flashing", "needs you, pulsing", "finished, flashing"};
  struct Nowhere : ms::Platform {
    std::string load(const char*) override { return ""; }
    bool save(const char*, const std::string&) override { return true; }
    void random(uint8_t*, size_t) override {}
    int minuteOfDay() override { return -1; }
    std::string id() override { return "a"; }
    std::string address() override { return ""; }
  } nowhere;
  auto* rows = static_cast<uint16_t*>(malloc(panel::WIDTH * panel::ROWS * 2));
  // "speed" does every scene, "speed3" only that one
  char only = FAULT[22];
  for (int scene = only ? only - '0' : 0; scene < (only ? only - '0' + 1 : 9); scene++) {
    auto* claude = new ms::Claude;
    auto* design = new Design;
    claude->begin(nowhere);
    design->begin(true, ABOUT.integrationName);
    ms::Millis t = 10000000;
    auto say = [&](int who, const char* event) {
      JsonDocument m;
      char id[2] = {char('a' + who), 0};
      m["event"] = event; m["at"] = t; m["session"] = id; m["turn"] = "t"; m["project"] = std::string("project-") + id; m["activity"] = "command";
      claude->message({"1", "Laptop", "", ""}, m.as<JsonObjectConst>(), t);
    };
    static const int COUNT[] = {0, 1, 2, 3, 4, 7, 3, 3, 3};
    for (int i = 0; i < COUNT[scene]; i++) { say(i, "prompt"); say(i, "tool"); }
    auto frames = [&](int n, const char* name) {
      int64_t think = 0, draw = 0, most = 0;
      for (int i = 0; i < n; i++) {
        t += 50;
        int64_t a = esp_timer_get_time();
        claude->update(t);
        ms::Show s = claude->show();
        if (s.layout == ms::Show::Layout::Message) { s.note = "2 computers connected"; s.computers = 2; s.brief = "2 computers"; }
        design->frame(s, t);
        int64_t b = esp_timer_get_time();
        if (name || !only) for (int top = 0; top < panel::WIDTH; top += panel::ROWS) design->draw(rows, top);  // profile.py skips the lead-up
        int64_t c = esp_timer_get_time();
        think += b - a; draw += c - b; most = std::max(most, c - a);
        vTaskDelay(1);
      }
      if (name) printf("SPEED %s: think %d draw %d most %d\n", name, int(think / n), int(draw / n), int(most));
    };
    frames(40, nullptr);
    if (scene >= 6) say(1, scene == 8 ? "finished" : "approval");
    if (scene == 7) frames(60, nullptr);
    frames(scene == 7 ? 34 : 24, SCENES[scene]);
    delete design; delete claude;
  }
  printf("SPEED done, %s takes %d bytes\n", ABOUT.designName, int(sizeof(Design)));
  for (;;) vTaskDelay(100);
}

void crashIf(const char* name) { if (fault(name)) *reinterpret_cast<volatile int*>(4) = 1; }

static bool said = false;
static void start() {
  said = true;
  printf("START slot=%s why=%d fault=%s undone=%d\n", esp_ota_get_running_partition()->label, esp_reset_reason(),
         const_cast<const char*>(FAULT) + 17, update::undone);
  if (update::rescue) printf("RESCUE %d\n", update::rescue);
#ifdef TRIAL
  printf("HOME %d\n", int(update::home));
#endif
}

namespace panel {
static uint16_t* pixels;
void begin() {
  start();
  if (fault("crash-at-start")) abort();
  if (!memcmp(const_cast<const char*>(FAULT) + 17, "speed", 5)) speed();
  pixels = static_cast<uint16_t*>(heap_caps_malloc(WIDTH * ROWS * 4, MALLOC_CAP_DMA));  // two buffers' worth, as on the real one
}
void brightness(int percent) { printf("LIGHT %d\n", percent); }
uint16_t* buffer() { return pixels; }
void send(int, int, int) {}
}  // namespace panel

void tell(const ms::Show& s) {
  static std::string shown;
  std::string t;
  auto line = [&](const std::string& w) { if (!w.empty()) t += w + "\n"; };
  line(s.title); line(s.note);
  for (const ms::Card& c : s.cards) { line(c.title); line(c.name); line(c.note); }
  if (t != shown) printf("SCREEN %s.\n", t.c_str());
  shown = t;
}

namespace wifi {
static esp_netif_t* net;
static volatile bool connected = false;
static ms::Joining joining;  // the real decisions, with a pretend radio
static volatile bool asked = false, visit = false;
static std::string wantedName, wantedPassword;
static ms::Millis toldAt = 0, answerAt = 0;

void begin(bool forceSetup) {
  if (!said) start();  // rescue mode may leave the screen alone
#ifdef TRIAL
  std::string name, password;
  const bool known = saved::read(name, password);
  if (known) printf("SAVED %s/%s\n", name.c_str(), password.c_str());
  joining.begin(known, forceSetup, now());
#else
  joining.begin(true, forceSetup, now());
#endif
  esp_netif_init();
  esp_event_loop_create_default();
  esp_netif_config_t c = ESP_NETIF_DEFAULT_ETH();
  net = esp_netif_new(&c);
  eth_mac_config_t m = ETH_MAC_DEFAULT_CONFIG();
  eth_phy_config_t p = ETH_PHY_DEFAULT_CONFIG();
  p.autonego_timeout_ms = 100;
  esp_eth_config_t e = ETH_DEFAULT_CONFIG(esp_eth_mac_new_openeth(&m), esp_eth_phy_new_dp83848(&p));
  esp_eth_handle_t eth;
  ESP_ERROR_CHECK(esp_eth_driver_install(&e, &eth));
  esp_netif_attach(net, esp_eth_new_netif_glue(eth));
  esp_event_handler_instance_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, [](void*, esp_event_base_t, int32_t, void*) { connected = true; }, nullptr, nullptr);
  if (!fault("no-network")) esp_eth_start(eth);
  esp_register_freertos_idle_hook([] { rested = esp_timer_get_time(); return true; });
  socket(AF_INET, SOCK_DGRAM, 0);  // the real one keeps a connection for answering names on the setup network, so there is one fewer for visitors
  mdns_init();
  mdns_hostname_set("deskglance-virtual");
  mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
}

void loop() {
  ms::Millis t = now();
  looped = esp_timer_get_time();
  if (visit) { visit = false; joining.visited(t); }
  if (asked) { asked = false; joining.lost(ms::Joining::Problem::None); joining.chosen(t); }
  if (joining.next(t) == ms::Joining::Do::Connect) answerAt = t + (wantedName.empty() ? 0 : 1500);
  if (answerAt && t >= answerAt && !fault("no-join") && (connected || !wantedName.empty())) {
    answerAt = 0;
    if (wantedName == "Nowhere") joining.lost(ms::Joining::Problem::NotFound);
    else if (wantedPassword == "wrong password") joining.lost(ms::Joining::Problem::Password);
    else joining.joined(t);
  }
  if (t > 4000) {
    static __NOINIT_ATTR uint32_t crashed, mark;  // these survive a crash, but not being switched off
    if (mark != 0xC4A54) { mark = 0xC4A54; crashed = 0; }
    if (fault("crash") || (fault("crash-3-times") && crashed++ < 3)) *reinterpret_cast<volatile int*>(4) = 1;
    if (fault("freeze")) for (;;) vTaskDelay(100);
    static bool done = false;
    if (fault("no-page") && !done) { done = true; vTaskSuspend(xTaskGetHandle("httpd")); }
  }
  if (t - toldAt > 5000) {
    toldAt = t;
    printf("HEALTH up=%d free=%u lowest=%u largest=%u stack=%u\n", int(t / 1000), unsigned(esp_get_free_heap_size()), unsigned(esp_get_minimum_free_heap_size()),
           unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)), unsigned(uxTaskGetStackHighWaterMark(nullptr)));
  }
}
void join(const std::string& name, const std::string& password) { wantedName = name; wantedPassword = password; asked = true; }
std::string scan() { return R"([{"name":"Home","signal":-40,"open":false},{"name":"Cafe","signal":-70,"open":true}])"; }
void visited() { visit = true; }
bool online() { return joining.online(); }
bool setupOpen() { return joining.setupOpen(); }
bool trying() { return asked || joining.trying(); }
const char* problem() { return ms::trouble(joining.problem()); }
ms::Millis visitedAt() { return joining.visitedAt(); }
std::string setupName() { return "DeskGlance-TEST"; }
std::string address() {
  esp_netif_ip_info_t ip = {};
  esp_netif_get_ip_info(net, &ip);
  char s[16];
  esp_ip4addr_ntoa(&ip.ip, s, sizeof s);
  return s;
}
}  // namespace wifi
