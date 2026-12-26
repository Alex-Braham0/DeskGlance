#include <esp_app_desc.h>
#include <esp_app_format.h>
#include <esp_http_server.h>
#include <esp_ota_ops.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <lwip/sockets.h>
#include <ArduinoJson.h>
#include "about.h"
#include "health.h"
#include "hardware.h"
#include "wifi_page.h"
#include <fcntl.h>
#include <cstring>

namespace web {

static ms::Door* door;
static ms::Device* device = nullptr;  // none in rescue mode
static const ms::Packed* look;

static std::string header(httpd_req_t* r, const char* name) {
  size_t n = httpd_req_get_hdr_value_len(r, name);
  if (!n || n > 256) return "";
  std::string s(n + 1, 0);
  httpd_req_get_hdr_value_str(r, name, &s[0], n + 1);
  s.resize(n);
  return s;
}

static esp_err_t reply(httpd_req_t* r, int status, const char* type, const char* body, size_t size) {
  char line[8];
  snprintf(line, sizeof line, "%d", status);
  httpd_resp_set_status(r, line);
  httpd_resp_set_type(r, type);
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  if (status == 401) httpd_resp_set_hdr(r, "WWW-Authenticate", "Basic realm=\"DeskGlance\"");
  return httpd_resp_send(r, body, size);
}

static const char FOREIGN[] = "That file isn't a DeskGlance version for this screen. It may have no page for changing it back, so you could get stuck with it. Nothing has changed.";

static esp_err_t say(httpd_req_t* r, const char* wrong) {
  JsonDocument doc;
  if (wrong == FOREIGN) doc["foreign"] = true;  // the page then offers to install it anyway
  if (wrong) doc["message"] = wrong; else doc["ok"] = true;
  std::string s;
  serializeJson(doc, s);
  return reply(r, wrong ? 400 : 200, "application/json", s.data(), s.size());
}

static bool sendPiece(void* r, const char* data, size_t size) { return !size || httpd_resp_send_chunk(static_cast<httpd_req_t*>(r), data, size) == ESP_OK; }

// Something long, unpacked as it goes out
static esp_err_t replyInPieces(httpd_req_t* r, const ms::Response& a, const std::string& ending = "") {
  httpd_resp_set_type(r, a.type.c_str());
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  bool ok = sendPiece(r, a.body.data(), a.body.size());
  for (const ms::Response::Piece& p : a.rest) ok = ok && (p.packed ? ms::unpack(*p.packed, sendPiece, r) : sendPiece(r, p.text.data(), p.text.size()));
  ok = ok && sendPiece(r, ending.data(), ending.size());
  return ok && httpd_resp_send_chunk(r, nullptr, 0) == ESP_OK ? ESP_OK : ESP_FAIL;  // ESP_FAIL hangs up, so half a page is never taken for a whole one
}

// The trial version says so on both pages. Added here, so that the normal version's pages have nothing about it
static std::string trialWords([[maybe_unused]] bool updates) {
#ifdef TRIAL
  std::string s = "<p id=\"trial\">";
  s += update::home == update::Home::Next
      ? "<b>This is a trial version.</b> It runs once. To end it, unplug the screen for 10 seconds: the original program then starts. "
        "Settings, connected computers and any other Wi-Fi you join are forgotten."
      : "<b>This is a trial version, and it can't go back to the original program. Don't unplug the screen.</b>";
  if (updates && update::home != update::Home::None)
    s += " Updates are off, as one would overwrite the original program.<style>#file,#send,#back{display:none}</style>";
  return s + "</p><script>document.querySelector('h1').after(document.getElementById('trial'))</script>";
#else
  return "";
#endif
}

static void restartSoon() {
  xTaskCreate([](void*) { vTaskDelay(pdMS_TO_TICKS(800)); esp_restart(); }, "restart", 2048, nullptr, 5, nullptr);
}

// Fills `out` from the upload. False when it stopped.
static bool receive(httpd_req_t* r, char* out, size_t size) {
  int stalls = 0;
  for (size_t got = 0; got < size;) {
    int n = httpd_req_recv(r, out + got, size - got);
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++stalls < 6) continue;
    if (n <= 0) return false;
    stalls = 0;
    got += n;
  }
  return true;
}

// Lets the screen draw now and then: a fast upload would otherwise keep the chip to itself until it thinks it is stuck.
static void share(size_t left) {
  if (left / 1024 % 8 == 0) vTaskDelay(1);
}

// Looks at the start of the file, because writing it destroys the previous version we could go back to.
// `insist`: the person has been told it isn't ours, and wants it all the same.
static const char* unsuitable(const char* start, bool insist) {
  esp_image_header_t image;
  esp_app_desc_t about;
  memcpy(&image, start, sizeof image);
  memcpy(&about, start + sizeof image + sizeof(esp_image_segment_header_t), sizeof about);
  if (image.magic != ESP_IMAGE_HEADER_MAGIC) return "That isn't a program for this screen. Nothing has changed.";
  if (image.chip_id != CONFIG_IDF_FIRMWARE_CHIP_ID) return "That program is for a different kind of chip. Nothing has changed.";
  if (about.magic_word != ESP_APP_DESC_MAGIC_WORD) return "That file is for installing with a cable. Choose the update file. Nothing has changed.";
  if (!insist && !ms::isOurs(start)) return FOREIGN;
  return nullptr;
}

static char part[1024];

// Writes a new version into the spare slot as it arrives.
static const char* install(httpd_req_t* r, size_t& left, bool insist) {
#ifdef TRIAL
  if (update::home != update::Home::None) return "This is a trial, and an update would overwrite the original program. Nothing has changed.";
#endif
  const esp_partition_t* slot = esp_ota_get_next_update_partition(nullptr);
  if (slot && r->content_len > slot->size) return "That file is too big for this screen. Nothing has changed.";
  if (!slot || r->content_len < 100000) return "That file is the wrong size for this screen. Nothing has changed.";
  static_assert(sizeof part >= sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t));
  static_assert(sizeof(esp_image_header_t) + sizeof(esp_image_segment_header_t) + sizeof(esp_app_desc_t) == ms::ABOUT_AT && sizeof part >= ms::ABOUT_AT + sizeof(ms::About));
  if (!receive(r, part, sizeof part)) { left = 0; return "The upload stopped part way. Nothing has changed."; }
  left -= sizeof part;
  if (const char* wrong = unsuitable(part, insist)) return wrong;
  update::approve();  // someone reached this page, so the running version works. The chip refuses updates until it is approved
  esp_ota_handle_t ota;
  if (esp_ota_begin(slot, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) return "The screen couldn't get ready to update.";
  for (size_t n = sizeof part;;) {
    wifi::visited();
    share(left);
    if (esp_ota_write(ota, part, n) != ESP_OK) { esp_ota_abort(ota); return "The screen couldn't save the update. It still runs the same version."; }
    if (!left) break;
    n = std::min(left, sizeof part);
    if (!receive(r, part, n)) { left = 0; esp_ota_abort(ota); return "The upload stopped part way. The screen still runs the same version."; }
    left -= n;
  }
  if (esp_ota_end(ota) != ESP_OK || esp_ota_set_boot_partition(slot) != ESP_OK) return "That file is damaged. The screen still runs the same version.";
  update::installed(slot->subtype);
  return nullptr;
}

// How joining and updating are going, for the page to follow.
static esp_err_t progress(httpd_req_t* r) {
  JsonDocument doc;
  doc["online"] = wifi::online();
  doc["address"] = wifi::address();
  doc["trying"] = wifi::trying();
  doc["problem"] = wifi::problem();
  doc["integration"] = ABOUT.integrationName;
  doc["design"] = ABOUT.designName;
  doc["version"] = esp_app_get_description()->version;
  const esp_partition_t* slot = esp_ota_get_next_update_partition(nullptr);
  doc["room"] = slot ? slot->size : 0;
  doc["trial"] = update::onTrial();
  doc["undone"] = update::undone;
  doc["rescue"] = update::rescue > 0;
  doc["health"] = serialized(ms::health::json(",\"frame\":" + std::to_string(frameMs) + ",\"slowest\":" + std::to_string(slowestMs) +
      ",\"mainRoom\":" + std::to_string(uxTaskGetStackHighWaterMark(xTaskGetHandle("main"))) + ",\"webRoom\":" + std::to_string(uxTaskGetStackHighWaterMark(nullptr))));  // the least each has had to spare
  slowestMs = 0;
  std::string s;
  serializeJson(doc, s);
  return reply(r, 200, "application/json", s.data(), s.size());
}

static esp_err_t handle(httpd_req_t* r) {
  static const char* METHODS[] = {"DELETE", "GET", "HEAD", "POST"};
  ms::Request q;
  q.method = r->method <= HTTP_POST ? METHODS[r->method] : "?";
  q.path = r->uri;
  size_t mark = q.path.find('?');
  bool insist = false;
  if (mark != std::string::npos) {
    std::string rest = q.path.substr(mark + 1);
    q.path.resize(mark);
    if (rest.rfind("id=", 0) == 0) q.argument = rest.substr(3);
    insist = rest == "anyway=1";
  }
  q.authorization = header(r, "Authorization");
  q.host = header(r, "Host");
  q.origin = header(r, "Origin");

  // During setup, any other address is a phone checking for a sign-in page: send it to ours
  if (wifi::setupOpen() && q.method == "GET" && q.host != "192.168.4.1" && q.host != wifi::address() && q.host != door->host()) {
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/wifi");
    return httpd_resp_send(r, nullptr, 0);
  }

  bool upload = q.path == "/api/v1/update" && q.method == "POST";
  if (!upload) {
    if (r->content_len > ms::Device::LARGEST_BODY) { say(r, "That message is too long."); return ESP_FAIL; }  // ESP_FAIL hangs up
    q.body.resize(r->content_len);
    for (size_t got = 0; got < r->content_len;) {
      int n = httpd_req_recv(r, &q.body[got], r->content_len - got);
      if (n <= 0) return ESP_FAIL;
      got += n;
    }
  }

  if (upload || q.path == "/wifi" || q.path == "/api/v1/wifi" || q.path == "/api/v1/wifi/state" || q.path == "/api/v1/previous") {
    int refused;
    { Lock l; refused = door->refuses(q); }
    if (refused) return reply(r, refused, "text/plain", "Not allowed", 11);
    if (q.path == "/wifi") return replyInPieces(r, ms::styledPage(WIFI_TOP, *look, {&WIFI_END}), trialWords(true));
    wifi::visited();
    if (q.path == "/api/v1/wifi/state") return progress(r);
    if (upload) {
      size_t left = r->content_len;
      const char* wrong = install(r, left, insist);
#ifdef VIRTUAL_CLOCK
      printf("UPDATE %s, %u left\n", wrong ? wrong : "taken", unsigned(left));
#endif
      // Read the rest of a refused file before answering, or the browser never hears why. The web server's own way takes far too long
      for (size_t n; wrong && left && r->content_len < 2000000; left -= n) {
        share(left);
        n = std::min(left, sizeof part);
        if (!receive(r, part, n)) return ESP_FAIL;
      }
      say(r, wrong);
      if (!wrong) restartSoon();
      return left ? ESP_FAIL : ESP_OK;
    }
    if (q.path == "/api/v1/previous") {
      if (q.method != "POST") return say(r, "Use POST.");
      const char* wrong = update::previous();
      if (!wrong) restartSoon();
      return say(r, wrong);
    }
    if (q.method == "GET") { std::string s = wifi::scan(); return reply(r, 200, "application/json", s.data(), s.size()); }
    JsonDocument in;
    std::string name = deserializeJson(in, q.body) ? "" : in["name"] | "", password = in["password"] | "";
    if (name.empty() || name.size() > 32) return say(r, "Enter the network's name, up to 32 characters.");
    if (password.size() > 63 || (!password.empty() && password.size() < 8)) return say(r, "Wi-Fi passwords have 8 to 63 characters. Leave it empty if the network has none.");
    say(r, nullptr);
    wifi::join(name, password);
    return ESP_OK;
  }

  if (!device) {  // rescue mode: every other page leads to the one for updates
    if (q.method != "GET") return reply(r, 503, "application/json", "{}", 2);
    httpd_resp_set_status(r, "302 Found");
    httpd_resp_set_hdr(r, "Location", "/wifi");
    return httpd_resp_send(r, nullptr, 0);
  }
  ms::Response a;
  { Lock l; a = device->handle(q, now()); }
  if (!a.rest.empty()) return replyInPieces(r, a, q.path == "/" ? trialWords(false) : "");
  return reply(r, a.status, a.type.c_str(), a.body.data(), a.body.size());
}

static void start() {
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 7168;
  c.uri_match_fn = httpd_uri_match_wildcard;
  c.lru_purge_enable = true;
  // Only as many visitors as there are connections for. With more, it never makes room by dropping the most silent one, and turns
  // everyone away for as long as the silent ones stay. Taken: 3 by the server itself, 1 by names() in wifi.cpp, 1 by answers() below
  c.max_open_sockets = CONFIG_LWIP_MAX_SOCKETS - 3 - 2;
  c.keep_alive_enable = true;  // and one that went away without a word is let go after a minute
  c.keep_alive_idle = 30;
  c.keep_alive_interval = 10;
  httpd_handle_t server;
  ESP_ERROR_CHECK(httpd_start(&server, &c));
  for (httpd_method_t m : {HTTP_GET, HTTP_POST, HTTP_DELETE}) {
    httpd_uri_t u = {};
    u.uri = "/*";
    u.method = m;
    u.handler = handle;
    httpd_register_uri_handler(server, &u);
  }
}

void begin(ms::Device& d, const ms::Packed& style) {
  door = device = &d;
  look = &style;
  start();
}

void beginRescue(ms::Door& d, const ms::Packed& style) {
  door = &d;
  look = &style;
  start();
}

bool answers() {
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0) return false;
  // The screen waits while we ask, so never for long. A stuck server can leave connect() hanging too
  timeval wait = {3, 0};
  setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
  fcntl(s, F_SETFL, O_NONBLOCK);
  sockaddr_in at = {};
  at.sin_family = AF_INET;
  at.sin_port = htons(80);
  std::string address = wifi::address();
  at.sin_addr.s_addr = inet_addr(address.c_str());
  std::string ask = "GET /wifi HTTP/1.0\r\nHost: " + address + "\r\n\r\n";
  char got[16] = {};
  connect(s, reinterpret_cast<sockaddr*>(&at), sizeof at);
  fd_set ready;
  FD_ZERO(&ready);
  FD_SET(s, &ready);
  bool open = select(s + 1, nullptr, &ready, nullptr, &wait) == 1;
  fcntl(s, F_SETFL, 0);
  bool ok = open && send(s, ask.data(), ask.size(), 0) == int(ask.size()) &&
            recv(s, got, 12, MSG_WAITALL) == 12 && (!memcmp(got + 9, "200", 3) || !memcmp(got + 9, "401", 3));  // 401: it has a password
  close(s);
  return ok;
}

}  // namespace web
