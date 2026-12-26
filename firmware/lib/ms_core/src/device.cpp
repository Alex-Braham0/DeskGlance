#include "device.h"
#include "page.h"
#include "text.h"

namespace ms {

static Response reply(JsonDocument& doc, int status = 200) {
  Response r;
  r.status = status;
  serializeJson(doc, r.body);
  return r;
}

static bool starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }

void Door::begin() {
  JsonDocument doc;
  if (!deserializeJson(doc, platform_.load("core"))) password_ = doc["password"] | "";
}

void Door::forgetPassword() {
  password_.clear();
  JsonDocument doc;
  if (deserializeJson(doc, platform_.load("core")) || !*(doc["password"] | "")) return;
  doc["password"] = "";
  std::string text;
  serializeJson(doc, text);
  platform_.save("core", text);
}

void Device::begin() {
  Door::begin();
  computers_.begin();
  JsonDocument doc;
  if (!deserializeJson(doc, platform_.load("core"))) {
    name_ = doc["name"] | "DeskGlance";
    brightness_ = doc["brightness"] | 80;
    timezone_ = doc["timezone"] | "UTC0";
  }
  product_.begin(platform_);
}

// Every reply to a computer carries our ID, so a different device that took over our address isn't mistaken for us.
Response Device::fail(int status, const char* error, const char* words) const {
  JsonDocument doc;
  doc["clock"] = platform_.id();
  doc["error"] = error;
  doc["message"] = words;
  return reply(doc, status);
}

// Stops other websites from using a browser on this network to reach the clock.
bool Door::ownPage(const Request& r) const {
  std::string host = r.host.substr(0, r.host.rfind(':') == std::string::npos ? r.host.size() : r.host.rfind(':'));
  std::string ours = platform_.address();
  ours = ours.substr(0, ours.find(':'));
  if (host != ours && host != this->host() && host != "192.168.4.1") return false;
  return r.origin.empty() || r.origin == "http://" + r.host;
}

bool Door::signedIn(const Request& r) const {
  if (password_.empty()) return true;
  if (!starts(r.authorization, "Basic ")) return false;
  std::string pair = decodeBase64(r.authorization.substr(6));
  size_t colon = pair.find(':');
  return colon != std::string::npos && sameSecret(pair.substr(colon + 1), password_);
}

Response Device::handle(const Request& r, Millis now) {
  if (r.body.size() > LARGEST_BODY) return fail(413, "too_big", "That message is too long.");
  if (r.method == "POST" && (r.path == "/api/v1/event" || r.path == "/api/v1/disconnect")) return fromComputer(r, now);
  if (r.method == "POST" && r.path == "/api/v1/pair")
    return r.origin.empty() ? pair(r.body, now) : fail(403, "website", "Websites can't use this.");
  if (!ownPage(r)) return fail(403, "website", "Open the screen by its own address.");
  if (r.method == "GET" && starts(r.path, "/connect/")) return connector(r.path.substr(9), now);
  if (!signedIn(r)) return fail(401, "password", "This screen has a password.");
  if (r.method == "GET" && r.path == "/") return page();
  if (r.method == "GET" && r.path == "/api/v1/status") return status(now);
  if (r.method == "POST" && r.path == "/api/v1/settings") return change(r.body);
  if (r.method == "POST" && r.path == "/api/v1/code") return code(now);
  if (r.method == "POST" && r.path == "/api/v1/test") { product_.test(name_, now); return status(now); }
  if (r.method == "DELETE" && r.path == "/api/v1/computers") {
    bool known = false;
    for (const Computer& c : computers_.all()) known |= c.id == r.argument;
    if (!known) return fail(404, "unknown", "That computer isn't connected.");
    if (!computers_.remove(r.argument)) return fail(500, "storage", "The screen couldn't save that.");
    product_.forget(r.argument);
    return status(now);
  }
  return fail(404, "unknown", "There is nothing here.");
}

Response styledPage(const Packed& top, const Packed& look, std::initializer_list<const Packed*> rest) {
  Response r;
  r.type = "text/html; charset=utf-8";
  r.rest = {{"", &top}, {"", &PAGE_LAYOUT}, {"", &look}};
  for (const Packed* p : rest) r.rest.push_back({"", p});
  return r;
}

Response Device::page() const { return styledPage(PAGE_TOP, look_, {&PAGE_MIDDLE, &product_.pageSection(), &PAGE_END}); }

Response Device::status(Millis now) const {
  JsonDocument doc;
  doc["clock"] = platform_.id();
  doc["version"] = product_.name();
  doc["address"] = platform_.address();
  doc["host"] = host();
  JsonObject s = doc["settings"].to<JsonObject>();
  s["name"] = name_;
  s["brightness"] = brightness_;
  s["timezone"] = timezone_;
  s["has_password"] = !password_.empty();
  product_.readSettings(s);
  product_.describe(doc["screen"].to<JsonObject>());
  JsonArray list = doc["computers"].to<JsonArray>();
  for (const Computer& c : computers_.all()) {  // never the keys
    JsonObject o = list.add<JsonObject>();
    o["id"] = c.id;
    o["name"] = c.name;
    if (c.seen >= 0) o["seconds_ago"] = (now - c.seen) / 1000;
  }
  return reply(doc);
}

Response Device::change(const std::string& body) {
  JsonDocument in;
  if (deserializeJson(in, body) || !in.is<JsonObject>()) return fail(400, "bad", "Those settings make no sense.");
  // Check everything first, so a mistake changes nothing.
  std::string name = name_, password = password_, timezone = timezone_;
  int brightness = brightness_;
  if (!in["name"].isNull()) {
    name = cleanText(in["name"] | "", 24);
    if (name.empty()) return fail(400, "name", "Give the screen a name.");
  }
  if (!in["password"].isNull()) password = cleanText(in["password"] | "", 64);
  if (!in["brightness"].isNull()) {
    brightness = in["brightness"] | -1;
    if (brightness < 5 || brightness > 100) return fail(400, "brightness", "Brightness goes from 5 to 100.");
  }
  if (!in["timezone"].isNull()) {
    timezone = in["timezone"] | "";
    if (timezone.empty() || timezone.size() > 48 || timezone != cleanText(timezone, 48)) return fail(400, "timezone", "Choose a time zone from the list.");
  }
  if (const char* wrong = product_.changeSettings(in.as<JsonObjectConst>())) return fail(400, "settings", wrong);
  JsonDocument out;
  out["name"] = name; out["password"] = password; out["brightness"] = brightness; out["timezone"] = timezone;
  std::string text;
  serializeJson(out, text);
  if (!platform_.save("core", text)) return fail(500, "storage", "The screen couldn't save that.");
  name_ = name; password_ = password; brightness_ = brightness; timezone_ = timezone;
  JsonDocument ok;
  ok["ok"] = true;
  return reply(ok);
}

Response Device::code(Millis now) {
  std::string code = computers_.newCode(now), url = "http://" + platform_.address() + "/connect/" + code;
  JsonDocument doc;
  doc["code"] = code;
  doc["seconds"] = Computers::CODE_LIFE / 1000;
  // On Windows, a line that downloads and runs in one step is blocked as malware. So it's a file to save, then a line to run it.
  doc["windows_file"] = "/connect/" + code + ".ps1";
  doc["windows"] = "powershell -NoProfile -ExecutionPolicy Bypass -File \"$HOME\\Downloads\\deskglance-" + code + ".ps1\"";  // its own name, or a second save becomes "(1)"
  doc["unix"] = "curl -fsS " + url + ".sh | sh";
  return reply(doc);
}

// What a new computer downloads: the helper, wrapped in a few lines that save it and connect.
Response Device::connector(const std::string& file, Millis now) {
  size_t dot = file.find('.');
  std::string code = file.substr(0, dot), kind = dot == std::string::npos ? "" : file.substr(dot);
  if (kind != ".ps1" && kind != ".sh") return fail(404, "unknown", "There is nothing here.");
  bool windows = kind == ".ps1";
  Response r;
  r.type = "text/plain; charset=utf-8";
  if (!computers_.codeMatches(code, now)) {
    const std::string words = "This line has expired or was already used. Open the screen's page and copy a new one.";
    r.body = windows ? "Write-Host \"" + words + "\"\n" : "echo \"" + words + "\"\nexit 1\n";
    return r;
  }
  std::string arguments = " connect " + platform_.address() + " " + platform_.id() + " " + code;
  r.body = windows ? "$folder = Join-Path $(if ($env:CLAUDE_CONFIG_DIR) { $env:CLAUDE_CONFIG_DIR } else { Join-Path $HOME '.claude' }) 'deskglance'\n"
                     "New-Item -ItemType Directory -Force $folder | Out-Null\n"
                     "$file = Join-Path $folder 'deskglance.ps1'\n"
                     "$text = @'\n"
                   : "set -e\n"
                     "folder=\"${CLAUDE_CONFIG_DIR:-$HOME/.claude}/deskglance\"\n"
                     "mkdir -p \"$folder\"\n"
                     "cat > \"$folder/deskglance.sh\" <<'DESKGLANCE_END'\n";
  r.rest = {{"", &product_.helper(windows)}, {""}};
  r.rest[1].text = windows ? "\n'@\n"
                      "[IO.File]::WriteAllText($file, $text)\n"
                      "powershell.exe -NoProfile -ExecutionPolicy Bypass -File $file" + arguments + "\nexit $LASTEXITCODE\n"
                    : "DESKGLANCE_END\n"
                      "exec sh \"$folder/deskglance.sh\"" + arguments + " < /dev/null\n";
  return r;
}

Response Device::pair(const std::string& body, Millis now) {
  JsonDocument in;
  if (deserializeJson(in, body)) return fail(400, "bad", "That request makes no sense.");
  if (!computers_.codeMatches(in["code"] | "", now))
    return fail(403, "code", "That code is wrong, expired or already used. Get a new one from the screen's page.");
  const Computer* c = computers_.add(in["computer"] | "", cleanText(in["machine"] | "", 64));
  if (!c) return fail(409, "full", "This screen already has 8 computers. Remove one on the screen's page first.");
  JsonDocument doc;
  doc["clock"] = platform_.id();
  doc["name"] = name_;
  doc["host"] = host();
  doc["key"] = c->key;
  return reply(doc);
}

Response Device::fromComputer(const Request& r, Millis now) {
  if (!r.origin.empty()) return fail(403, "website", "Websites can't use this.");
  Computer* c = starts(r.authorization, "Bearer ") ? computers_.byKey(r.authorization.substr(7)) : nullptr;
  if (!c) return fail(401, "not_connected", "This computer isn't connected to the screen.");
  if (r.path == "/api/v1/disconnect") {
    // The computer asks until it gets an answer. 200 confirms it, once it is saved. If that answer is lost it asks again, and the
    // 401 above confirms it just as well: its key is unknown. So neither side ever has to confirm a confirmation
    std::string id = c->id, name = c->name;
    if (!computers_.remove(id)) return fail(500, "storage", "The screen couldn't save that.");
    product_.forget(id);
    product_.left(name, now);
  } else {
    JsonDocument in;
    if (deserializeJson(in, r.body) || !in.is<JsonObject>() || !product_.message(*c, in.as<JsonObjectConst>(), now))
      return fail(400, "bad", "That message makes no sense.");
    c->seen = now;
  }
  JsonDocument doc;
  doc["clock"] = platform_.id();
  doc["ok"] = true;
  return reply(doc);
}

}  // namespace ms
