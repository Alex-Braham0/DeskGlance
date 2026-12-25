#include <nvs.h>
#include <cstring>
#include "installer.h"

// Espressif's Wi-Fi driver keeps its details here, and the factory program uses that driver (reported by another owner,
// not checked on our screen). Read by hand and never written: the driver itself might tidy up what the factory needs later.
bool saved::read(std::string& name, std::string& password) {
  nvs_handle_t h;
  if (nvs_open("nvs.net80211", NVS_READONLY, &h) != ESP_OK) return false;
  uint8_t ssid[36] = {}, word[65] = {};
  size_t a = sizeof ssid, b = sizeof word;
  bool ok = nvs_get_blob(h, "sta.ssid", ssid, &a) == ESP_OK && a == sizeof ssid;
  if (nvs_get_blob(h, "sta.pswd", word, &b) != ESP_OK) word[0] = 0;  // an open network
  nvs_close(h);
  uint32_t n = 0;
  memcpy(&n, ssid, sizeof n);
  if (!ok || !n || n > 32) return false;
  name.assign(reinterpret_cast<char*>(ssid) + 4, n);
  password.assign(reinterpret_cast<char*>(word), strnlen(reinterpret_cast<char*>(word), 64));
  return true;
}
