// Copied from ../../device/src/wifi.cpp. Different here: it uses the details the factory program saved, and writes nothing
// to storage until a new firmware is about to take over. No name lookup and no internet time.
#include <esp_event.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <cstring>
#include <algorithm>
#include <vector>
#include "installer.h"
#include "joining.h"
#include "text.h"

namespace wifi {

static esp_netif_t *station, *hotspot;
static ms::Joining joining;             // only the main loop uses it. The rest leave word in the flags below
static volatile bool got = false, dropped = false, visit = false, asked = false;
static volatile uint8_t reason = 0;
static bool typed = false;               // the details came from our own page, not the factory's
static wifi_config_t wanted;
static uint8_t mac[6];

static void heard(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) { dropped = false; got = true; }
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    reason = static_cast<wifi_event_sta_disconnected_t*>(data)->reason;
    got = false;
    dropped = true;
  }
}

// Answers every name with our own address, which makes a phone open the setup page by itself.
static void names(void*) {
  int s;
  while ((s = socket(AF_INET, SOCK_DGRAM, 0)) < 0) vTaskDelay(pdMS_TO_TICKS(1000));  // all in use just now
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(53);
  bind(s, reinterpret_cast<sockaddr*>(&at), sizeof at);
  static uint8_t p[300];
  for (;;) {
    sockaddr_in from;
    socklen_t size = sizeof from;
    int n = recvfrom(s, p, sizeof p - 16, 0, reinterpret_cast<sockaddr*>(&from), &size);
    if (!joining.setupOpen() || n < 17 || p[2] & 0x80 || p[4] || p[5] != 1) continue;
    int q = 12;
    while (q < n && p[q]) q += p[q] + 1;
    q += 5;
    if (q > n) continue;
    bool plain = !p[q - 4] && p[q - 3] == 1;  // we have an ordinary address, and none of the newer kinds
    p[2] = 0x81; p[3] = 0x80; p[6] = 0; p[7] = plain; p[8] = p[9] = p[10] = p[11] = 0;
    static const uint8_t ANSWER[] = {0xC0, 12, 0, 1, 0, 1, 0, 0, 0, 30, 0, 4, 192, 168, 4, 1};
    memcpy(p + q, ANSWER, sizeof ANSWER);
    sendto(s, p, q + (plain ? sizeof ANSWER : 0), 0, reinterpret_cast<sockaddr*>(&from), size);
  }
}

std::string setupName() {
  char s[24];
  snprintf(s, sizeof s, "DeskGlance-%02X%02X", mac[4], mac[5]);
  return s;
}

static void openSetup() {
  wifi_config_t c = {};
  std::string name = setupName();
  memcpy(c.ap.ssid, name.c_str(), name.size());
  c.ap.max_connection = 3;
  c.ap.authmode = WIFI_AUTH_OPEN;
  esp_wifi_set_mode(WIFI_MODE_APSTA);
  esp_wifi_set_config(WIFI_IF_AP, &c);
}

static void fill(const std::string& name, const std::string& password) {
  wanted = {};
  memcpy(wanted.sta.ssid, name.data(), std::min(name.size(), sizeof wanted.sta.ssid));
  memcpy(wanted.sta.password, password.data(), std::min(password.size(), sizeof wanted.sta.password));
  wanted.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;  // the strongest of several with the same name
  wanted.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
}

void begin() {
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  esp_netif_init();
  esp_event_loop_create_default();
  station = esp_netif_create_default_wifi_sta();
  hotspot = esp_netif_create_default_wifi_ap();
  esp_netif_set_hostname(station, "deskglance-installer");
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  init.nvs_enable = 0;  // the driver mustn't touch the factory's details, in case we go back to it
  ESP_ERROR_CHECK(esp_wifi_init(&init));
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, heard, nullptr, nullptr);
  esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, heard, nullptr, nullptr);
  esp_wifi_set_mode(WIFI_MODE_STA);
  std::string name, password;
  bool known = saved::read(name, password);
  if (known) {
    fill(name, password);
    known = esp_wifi_set_config(WIFI_IF_STA, &wanted) == ESP_OK;
  }
  ESP_ERROR_CHECK(esp_wifi_start());
  joining.begin(known, false, now());
  xTaskCreate(names, "names", 2048, nullptr, 2, nullptr);
}

void join(const std::string& name, const std::string& password) {
  if (asked) return;  // still busy with the last one
  fill(name, password);
  asked = true;
}

void visited() { visit = true; }

std::string scan() {
  esp_err_t e = esp_wifi_scan_start(nullptr, true);
  for (int i = 0; i < 12 && e == ESP_ERR_WIFI_STATE; i++) {  // it can't look around while it is joining
    vTaskDelay(pdMS_TO_TICKS(500));
    e = esp_wifi_scan_start(nullptr, true);
  }
  std::string out = "[";
  if (e == ESP_OK) {
    wifi_ap_record_t ap;
    std::vector<std::string> names;
    for (int i = 0; i < 20 && esp_wifi_scan_get_ap_record(&ap) == ESP_OK; i++) {
      std::string name = ms::cleanText(reinterpret_cast<char*>(ap.ssid), 32);
      if (name.empty() || std::count(names.begin(), names.end(), name) || name != reinterpret_cast<char*>(ap.ssid)) continue;  // a name we can't repeat exactly wouldn't join
      names.push_back(name);
      out += (out.size() > 1 ? ",{\"name\":" : "{\"name\":") + web::quoted(name) + ",\"open\":" + (ap.authmode == WIFI_AUTH_OPEN ? "true}" : "false}");
    }
    esp_wifi_clear_ap_list();
  }
  return out + "]";
}

bool online() { return joining.online(); }
bool setupOpen() { return joining.setupOpen(); }
bool trying() { return asked || joining.trying(); }
const char* problem() { return ms::trouble(joining.problem()); }
ms::Millis visitedAt() { return joining.visitedAt(); }

std::string address() {
  esp_netif_ip_info_t ip = {};
  esp_netif_get_ip_info(online() ? station : hotspot, &ip);
  char s[16];
  esp_ip4addr_ntoa(&ip.ip, s, sizeof s);
  return s;
}

static ms::Joining::Problem why(int r) {
  using P = ms::Joining::Problem;
  if (r == WIFI_REASON_ASSOC_LEAVE) return P::None;  // we left by ourselves
  if (r == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT || r == WIFI_REASON_HANDSHAKE_TIMEOUT || r == WIFI_REASON_AUTH_FAIL || r == WIFI_REASON_MIC_FAILURE) return P::Password;
  if (r == WIFI_REASON_NO_AP_FOUND) return P::NotFound;
  return P::Other;
}

void loop() {
  ms::Millis t = now();
  if (visit) { visit = false; joining.visited(t); }
  if (dropped) { dropped = false; joining.lost(why(reason)); }
  if (got) joining.joined(t);
  if (asked) {
    // The driver refuses new details until it has let go of the old network, so ask again next time round
    static bool leaving = false;
    static ms::Millis since;
    if (!leaving) { leaving = true; since = t; esp_wifi_disconnect(); return; }
    esp_err_t e = esp_wifi_set_config(WIFI_IF_STA, &wanted);
    if (e == ESP_ERR_WIFI_STATE && t - since < 10000) return;
    leaving = false;
    got = false;
    dropped = false;
    joining.chosen(t);
    typed = true;
    if (e != ESP_OK) joining.refused();
    asked = false;
  }
  switch (joining.next(t)) {
    case ms::Joining::Do::Connect: {
      wifi_ap_record_t ap;
      if (esp_wifi_sta_get_ap_info(&ap) == ESP_OK) esp_wifi_disconnect();  // joined, but never given an address: start over
      esp_wifi_connect();
      break;
    }
    case ms::Joining::Do::OpenSetup: openSetup(); break;
    case ms::Joining::Do::CloseSetup: esp_wifi_set_mode(WIFI_MODE_STA); break;
    case ms::Joining::Do::Nothing: break;
  }
}

void finish() {
  bool keep = typed && online();
  esp_wifi_stop();
  if (!keep) return;  // the factory's own details are still where the next program's driver looks for them
  esp_wifi_deinit();
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
  if (esp_wifi_init(&init) != ESP_OK) return;
  esp_wifi_set_storage(WIFI_STORAGE_FLASH);  // let the driver write them itself, in its own way
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_config(WIFI_IF_STA, &wanted);
  esp_wifi_deinit();
}

}  // namespace wifi
