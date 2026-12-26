#include <esp_app_desc.h>
#include <esp_flash.h>
#include <esp_http_server.h>
#include <esp_system.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <algorithm>
#include <cstring>
#include "about.h"  // ABOUT must be used somewhere, or the linker leaves our mark out
#include "assets.h"
#include "health.h"
#include "installer.h"

namespace web {

std::string quoted(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    if (uint8_t(c) >= 0x20) out += c;
  }
  return out + "\"";
}

static std::string header(httpd_req_t* r, const char* name) {
  size_t n = httpd_req_get_hdr_value_len(r, name);
  if (!n || n > 256) return "";
  std::string s(n + 1, 0);
  httpd_req_get_hdr_value_str(r, name, &s[0], n + 1);
  s.resize(n);
  return s;
}

static esp_err_t reply(httpd_req_t* r, const char* status, const char* type, const std::string& body) {
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, type);
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, body.data(), body.size());
}
static esp_err_t say(httpd_req_t* r, const char* wrong) {
  return reply(r, wrong ? "400 Bad Request" : "200 OK", "application/json", wrong ? "{\"message\":" + quoted(wrong) + "}" : "{\"ok\":true}");
}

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
static void share(size_t left) { if (left / 1024 % 8 == 0) vTaskDelay(1); }

static char part[4096];

static const char* take(httpd_req_t* r, size_t& left) {
  const char* broke = "The upload stopped part way. Nothing was installed.";
  const char* wrong = nullptr;
  bool open = false;
  while (left && !wrong) {
    size_t n = std::min(left, sizeof part);
    if (!receive(r, part, n)) { left = 0; wrong = broke; break; }
    left -= n;
    const uint8_t* data = reinterpret_cast<uint8_t*>(part);
    if (!open) { wrong = change::start(data, n, r->content_len); open = !wrong; }
    if (!wrong) wrong = change::write(data, n);
    wifi::visited();
    share(left);
  }
  if (!r->content_len) return "That file is empty.";
  if (!wrong) return change::finish(header(r, "X-Sha256"));
  if (open) change::stopped();
  return wrong;
}

static std::string state() {
  static const char* LAYOUTS[] = {"factory", "new", "other"};
  static const char* PHASES[] = {"idle", "receiving", "checking", "ready", "changing", "leaving"};
  auto yes = [](bool b) { return b ? "true" : "false"; };
  const change::File& f = change::file();
  std::string s = std::string("{\"installer\":") + quoted(esp_app_get_description()->version) + ",\"board\":" + quoted(ABOUT.board) + ",\"layout\":1,\"list\":" + quoted(LIST_ADDRESS);
#ifdef REHEARSAL
  s += ",\"rehearsal\":true";
#else
  s += ",\"rehearsal\":false";
#endif
  s = s + ",\"storage\":\"" + LAYOUTS[int(change::layout())] + "\",\"phase\":\"" + PHASES[int(change::phase())] + "\",\"canTake\":" + yes(change::canTake()) +
      ",\"canLeave\":" + yes(change::canLeave()) + ",\"room\":" + std::to_string(change::room()) + ",\"online\":" + yes(wifi::online()) + ",\"trying\":" + yes(wifi::trying()) +
      ",\"setup\":" + yes(wifi::setupOpen()) + ",\"problem\":" + quoted(wifi::problem()) + ",\"address\":" + quoted(wifi::address()) + ",\"health\":" + ms::health::json() + ",\"file\":";
  if (!f.ready) return s + "null}";
  return s + "{\"size\":" + std::to_string(f.size) + ",\"sha256\":" + quoted(f.sha256) + ",\"ours\":" + yes(f.ours) + ",\"version\":" + quoted(f.version) + "}}";
}

static esp_err_t backup(httpd_req_t* r) {
  // It holds the Wi-Fi password, and anybody nearby can join the setup network
  if (wifi::setupOpen()) return say(r, "Join your Wi-Fi first. The setup network is open to anybody nearby.");
  // Sent plainly, as the web server's own way of sending in parts takes three small messages for each
  static const char HEAD[] = "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: 4194304\r\nCache-Control: no-store\r\n"
                             "Content-Disposition: attachment; filename=\"screen-backup.bin\"\r\n\r\n";
  auto send = [&](const char* data, size_t size) {
    for (int n; size; data += n, size -= n) if ((n = httpd_send(r, data, size)) <= 0) return false;
    return true;
  };
  if (!send(HEAD, sizeof HEAD - 1)) return ESP_FAIL;
  for (uint32_t at = 0; at < 0x400000; at += sizeof part) {
    if (esp_flash_read(nullptr, part, at, sizeof part) != ESP_OK || !send(part, sizeof part)) return ESP_FAIL;
    change::used();
    share(at);
  }
  return ESP_OK;
}

static esp_err_t handle(httpd_req_t* r) {
  std::string path = r->uri, host = header(r, "Host"), origin = header(r, "Origin");
  path = path.substr(0, path.find('?'));
  bool get = r->method == HTTP_GET;
  bool mine = host == wifi::address() || (wifi::setupOpen() && host == "192.168.4.1");
#ifdef VIRTUAL
  mine |= host.rfind("127.0.0.1:", 0) == 0;  // a browser on this PC, for trying the page
#endif
  if (!mine) {
    if (!wifi::setupOpen() || !get) return reply(r, "403 Forbidden", "text/plain", "Not allowed");
    httpd_resp_set_hdr(r, "Location", "http://192.168.4.1/");  // a phone looking for a sign-in page: send it to ours
    return reply(r, "302 Found", "text/plain", "");
  }
  if (!origin.empty() && origin != "http://" + host) return reply(r, "403 Forbidden", "text/plain", "Not allowed");  // another website
  change::used();
  wifi::visited();

  if (path == "/api/firmware" && !get) {
    size_t left = r->content_len;
    const char* wrong = take(r, left);
#ifdef VIRTUAL
    printf("UPLOAD %s\n", wrong ? wrong : "taken");
#endif
    // Read the rest of a refused file before answering, or the browser never hears why
    for (size_t n; wrong && left && r->content_len < 5000000; left -= n) {
      share(left);
      n = std::min(left, sizeof part);
      if (!receive(r, part, n)) return ESP_FAIL;
    }
    if (wrong) say(r, wrong); else reply(r, "200 OK", "application/json", state());
    return left ? ESP_FAIL : ESP_OK;
  }
  if (r->content_len > 256) { say(r, "That message is too long."); return ESP_FAIL; }  // ESP_FAIL hangs up
  std::string body(r->content_len, 0);
  if (!receive(r, &body[0], body.size())) return ESP_FAIL;
  // The parts of a message are lines
  size_t cut = body.find('\n');
  std::string first = body.substr(0, cut), second = cut == std::string::npos ? "" : body.substr(cut + 1);

  if (get && path == "/api/state") return reply(r, "200 OK", "application/json", state());
  if (get && path == "/api/wifi") return reply(r, "200 OK", "application/json", wifi::scan());
  if (get && path == "/api/backup") return backup(r);
  if (get && path == "/") {
    httpd_resp_set_type(r, "text/html; charset=utf-8");
    httpd_resp_set_hdr(r, "Cache-Control", "no-store");
    httpd_resp_set_hdr(r, "Content-Encoding", "gzip");  // the browser unpacks it
    return httpd_resp_send(r, reinterpret_cast<const char*>(PAGE), sizeof PAGE);
  }
  if (!get && path == "/api/wifi") {
    if (first.empty() || first.size() > 32) return say(r, "Enter the network's name, up to 32 characters.");
    if (second.size() > 63 || (!second.empty() && second.size() < 8)) return say(r, "Wi-Fi passwords have 8 to 63 characters. Leave it empty if the network has none.");
    say(r, nullptr);
    wifi::join(first, second);
    return ESP_OK;
  }
  if (!get && path == "/api/install") return say(r, change::install(first, second == "anyway"));
  if (!get && path == "/api/leave") return say(r, change::leave());
  return reply(r, "404 Not Found", "text/plain", "Not found");
}

void begin() {
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 7168;
  c.uri_match_fn = httpd_uri_match_wildcard;
  c.lru_purge_enable = true;
  // Only as many visitors as there are connections for. With more, it never makes room by dropping the most silent one, and turns
  // everyone away for as long as the silent ones stay. Taken: 3 by the server itself, 1 by names() in wifi.cpp
  c.max_open_sockets = CONFIG_LWIP_MAX_SOCKETS - 3 - 1;
  c.keep_alive_enable = true;  // and one that went away without a word is let go after a minute
  c.keep_alive_idle = 30;
  c.keep_alive_interval = 10;
  httpd_handle_t server;
  ESP_ERROR_CHECK(httpd_start(&server, &c));
  for (httpd_method_t m : {HTTP_GET, HTTP_POST}) {
    httpd_uri_t u = {};
    u.uri = "/*";
    u.method = m;
    u.handler = handle;
    httpd_register_uri_handler(server, &u);
  }
}

}  // namespace web
