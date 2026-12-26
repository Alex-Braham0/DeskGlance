#include <ArduinoJson.h>
#include <esp_event.h>
#include <esp_mac.h>
#include <esp_netif.h>
#include <esp_netif_sntp.h>
#include <esp_wifi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <mdns.h>
#include <cstring>
#include <algorithm>
#include "hardware.h"
#include "joining.h"
#include "text.h"

namespace wifi {

static esp_netif_t *station, *hotspot;
static ms::Joining joining;             // only the main loop uses it. The rest leave word in the flags below
static volatile bool got = false, dropped = false, visit = false, asked = false;
static volatile uint8_t reason = 0;
static bool announced = false;
static wifi_config_t wanted;
static uint8_t mac[6];

static bool known() {  // has a network been saved?
  wifi_config_t c = {};
  esp_wifi_get_config(WIFI_IF_STA, &c);
  return c.sta.ssid[0] != 0;
}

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
  static bool answering = false;  // only the setup network needs this, so until then its memory stays free
  if (!answering) answering = xTaskCreate(names, "names", 2048, nullptr, 2, nullptr) == pdPASS;
  wifi_config_t c = {};
  std::string name = setupName();
  memcpy(c.ap.ssid, name.c_str(), name.size());
  c.ap.max_connection = 3;
  c.ap.authmode = WIFI_AUTH_OPEN;
  esp_wifi_set_mode(WIFI_MODE_APSTA);
  esp_wifi_set_config(WIFI_IF_AP, &c);
}

static void want(const std::string& name, const std::string& password) {
  wanted = {};
  memcpy(wanted.sta.ssid, name.data(), std::min(name.size(), sizeof wanted.sta.ssid));
  memcpy(wanted.sta.password, password.data(), std::min(password.size(), sizeof wanted.sta.password));
  wanted.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;  // the strongest of several with the same name
  wanted.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
}

void begin(bool forceSetup) {
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  esp_netif_init();
  esp_event_loop_create_default();
  station = esp_netif_create_default_wifi_sta();
  hotspot = esp_netif_create_default_wifi_ap();
  char host[24];
  snprintf(host, sizeof host, "deskglance-%02x%02x%02x", mac[3], mac[4], mac[5]);
  esp_netif_set_hostname(station, host);
  wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();
#ifdef TRIAL
  init.nvs_enable = 0;  // the driver mustn't touch the original program's details
#endif
  if (esp_wifi_init(&init) != ESP_OK) {  // it remembers the network by itself. With broken storage it can still open the setup network
    init.nvs_enable = false;
    ESP_ERROR_CHECK(esp_wifi_init(&init));
  }
#ifdef TRIAL
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
#endif
  esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID, heard, nullptr, nullptr);
  esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP, heard, nullptr, nullptr);
  esp_wifi_set_mode(WIFI_MODE_STA);
#ifdef TRIAL
  std::string name, password;
  if (saved::read(name, password)) { want(name, password); esp_wifi_set_config(WIFI_IF_STA, &wanted); }
#endif
  ESP_ERROR_CHECK(esp_wifi_start());
  joining.begin(known(), forceSetup, now());
  mdns_init();
  mdns_hostname_set(host);
  mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
}

void join(const std::string& name, const std::string& password) {
  if (asked) return;  // still busy with the last one
  want(name, password);
  asked = true;
}

void visited() { visit = true; }

std::string scan() {
  JsonDocument doc;
  JsonArray list = doc.to<JsonArray>();
  esp_err_t e = esp_wifi_scan_start(nullptr, true);
  for (int i = 0; i < 12 && e == ESP_ERR_WIFI_STATE; i++) {  // it can't look around while it is joining
    vTaskDelay(pdMS_TO_TICKS(500));
    e = esp_wifi_scan_start(nullptr, true);
  }
  if (e == ESP_OK) {
    wifi_ap_record_t ap;
    for (int i = 0; i < 20 && esp_wifi_scan_get_ap_record(&ap) == ESP_OK; i++) {
      std::string name = ms::cleanText(reinterpret_cast<char*>(ap.ssid), 32);
      bool again = false;
      for (JsonObjectConst o : list) again |= name == (o["name"] | "");
      if (name.empty() || again || name != reinterpret_cast<char*>(ap.ssid)) continue;  // a name we can't repeat exactly wouldn't join
      JsonObject o = list.add<JsonObject>();
      o["name"] = name;
      o["signal"] = ap.rssi;
      o["open"] = ap.authmode == WIFI_AUTH_OPEN;
    }
    esp_wifi_clear_ap_list();
  }
  std::string text;
  serializeJson(doc, text);
  return text;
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
    if (e != ESP_OK) joining.refused();
    asked = false;
  }
  if (joining.online() && !announced) {
    announced = true;
    esp_sntp_config_t c = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    esp_netif_sntp_init(&c);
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

}  // namespace wifi
