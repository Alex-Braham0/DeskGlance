// Stand-ins for the screen and Wi-Fi, used only on the simulated chip. Everything else is the real installer.
// It can also misbehave or stop on purpose: tests/virtual_installer.py writes what to do into FAULT.
#include <esp_eth.h>
#include <esp_eth_netif_glue.h>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_netif.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "installer.h"
#include "joining.h"

extern const volatile char FAULT[32];
const volatile char FAULT[32] = "INSTALLER-FAULT:none";
bool fault(const char* name) {
  for (int i = 0;; i++) {
    if (FAULT[16 + i] != name[i]) return false;
    if (!name[i]) return true;
  }
}

void step(const char* name) {
  printf("STEP %s\n", name);
  char cut[20];
  snprintf(cut, sizeof cut, "cut-%s", name);
  if (!fault(cut)) return;
  printf("STOPPED\n");
  for (;;) { esp_task_wdt_reset(); vTaskDelay(10); }
}

// The simulated chip has no voltage sensor, and Espressif's start-up code waits for it for ever
extern "C" uint32_t __wrap_adc_hal_self_calibration() { return 0; }

namespace panel {
static uint16_t* pixels;
void begin() {
  printf("START installer slot=%s why=%d storage=%d fault=%s\n", esp_ota_get_running_partition()->label, esp_reset_reason(), int(change::layout()), const_cast<const char*>(FAULT) + 16);
  if (fault("crash")) abort();
  pixels = static_cast<uint16_t*>(heap_caps_malloc(WIDTH * ROWS * 2, MALLOC_CAP_DMA));
}
void brightness(int percent) { printf("LIGHT %d\n", percent); }
uint16_t* buffer() { return pixels; }
void send(int top, int, int) {
  if (!fault("picture")) return;
  static char row[WIDTH + 1];
  for (int y = 0; y < ROWS; y++) {
    for (int x = 0; x < WIDTH; x++) row[x] = "0123456789ABCDEF"[pixels[y * WIDTH + x] >> 4 & 15];  // the red part, high byte first
    printf("ROW %d %s\n", top + y, row);
    esp_task_wdt_reset();
  }
}
}  // namespace panel

namespace wifi {
static esp_netif_t* net;
static volatile bool connected = false, asked = false, visit = false;
static ms::Joining joining;  // the real decisions, with a pretend radio
static std::string wantedName, wantedPassword;
static ms::Millis answerAt = 0, toldAt = 0;

void begin() {
  bool known = saved::read(wantedName, wantedPassword);
  printf("SAVED %s/%s\n", wantedName.c_str(), wantedPassword.c_str());
  joining.begin(known, false, now());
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
  esp_eth_start(eth);
  socket(AF_INET, SOCK_DGRAM, 0);  // the real one keeps a connection for answering names on the setup network, so there is one fewer for visitors
}

void loop() {
  ms::Millis t = now();
  if (visit) { visit = false; joining.visited(t); }
  if (asked) { asked = false; joining.lost(ms::Joining::Problem::None); joining.chosen(t); }
  if (joining.next(t) == ms::Joining::Do::Connect) answerAt = t + 1000;
  if (answerAt && t >= answerAt && connected) {
    answerAt = 0;
    if (wantedName != "Home") joining.lost(ms::Joining::Problem::NotFound);
    else if (wantedPassword != "right password") joining.lost(ms::Joining::Problem::Password);
    else joining.joined(t);
  }
  if (t > 4000 && fault("crash-later")) *reinterpret_cast<volatile int*>(4) = 1;
  if (t > 4000 && fault("freeze")) for (;;) vTaskDelay(100);
  if (t - toldAt > 5000) {
    toldAt = t;
    printf("HEALTH up=%d free=%u lowest=%u stack=%u web=%u\n", int(t / 1000), unsigned(esp_get_free_heap_size()), unsigned(esp_get_minimum_free_heap_size()),
           unsigned(uxTaskGetStackHighWaterMark(nullptr)), unsigned(uxTaskGetStackHighWaterMark(xTaskGetHandle("httpd"))));
  }
}
void join(const std::string& name, const std::string& password) { wantedName = name; wantedPassword = password; asked = true; }
std::string scan() { return R"([{"name":"Home","open":false},{"name":"Cafe","open":true}])"; }
void visited() { visit = true; }
bool online() { return joining.online(); }
bool setupOpen() { return joining.setupOpen(); }
bool trying() { return asked || joining.trying(); }
const char* problem() { return ms::trouble(joining.problem()); }
std::string setupName() { return "DeskGlance-TEST"; }
std::string address() {
  esp_netif_ip_info_t ip = {};
  esp_netif_get_ip_info(net, &ip);
  char s[16];
  esp_ip4addr_ntoa(&ip.ip, s, sizeof s);
  return s;
}
void finish() { printf("WIFI finished with %s\n", wantedName.c_str()); }
}  // namespace wifi
