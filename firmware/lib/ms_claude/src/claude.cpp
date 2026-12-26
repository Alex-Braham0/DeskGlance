#include "claude.h"
#include <algorithm>
#include "helpers.h"
#include "text.h"

namespace ms {

constexpr Millis TOUR = 6000, MOMENT = 10000, STALE = 60000, TEST = 5000, TURN = 4000, REMIND = 20000, RINGS = 7000;

// --- Words

static const char* doing(const std::string& a) {
  return a.empty() ? "Thinking" : a == "command" ? "Running a command" : a == "read" ? "Reading files" : a == "edit" ? "Editing files"
       : a == "web" ? "Searching the web" : a == "helper" ? "Using a helper" : "Using a tool";
}
static const char* brief(const std::string& a) {
  return a.empty() ? "Thinking" : a == "command" ? "Command" : a == "read" ? "Reading" : a == "edit" ? "Editing"
       : a == "web" ? "Web" : a == "helper" ? "Helper" : "Tool";
}
static Act act(const std::string& a) {
  return a.empty() ? Act::Think : a == "command" ? Act::Command : a == "read" ? Act::Read : a == "edit" ? Act::Edit
       : a == "web" ? Act::Web : a == "helper" ? Act::Helper : Act::Tool;
}
static const char* wants(const std::string& a) {
  return a == "command" ? "Wants to run a command" : a == "read" ? "Wants to read files" : a == "edit" ? "Wants to edit files"
       : a == "web" ? "Wants to use the web" : "Wants to use a tool";
}
static const char* reason(const std::string& e) {
  return e == "rate_limit" ? "Usage limit reached" : e == "billing_error" || e == "account_on_hold" ? "Billing problem"
       : e == "authentication_failed" || e == "oauth_org_not_allowed" || e == "cloud_credential_error" ? "Sign in again"
       : e == "server_error" ? "Claude is having trouble" : e == "max_output_tokens" ? "The reply got too long"
       : e == "model_not_found" ? "Model not found" : "Stopped by an error";
}

static const char* shortReason(const std::string& e) {  // to be read across a room
  return e == "rate_limit" ? "Usage limit" : e == "billing_error" || e == "account_on_hold" ? "Billing"
       : e == "authentication_failed" || e == "oauth_org_not_allowed" || e == "cloud_credential_error" ? "Sign in"
       : e == "server_error" ? "Try later" : e == "max_output_tokens" ? "Too long" : e == "model_not_found" ? "No model" : "Error";
}
static std::string clockwork(Millis ms) {  // 4:35, or 1h 5m
  long t = long(std::max<Millis>(ms, 0) / 1000);
  char b[24];
  if (t < 3600) snprintf(b, sizeof b, "%ld:%02ld", t / 60, t % 60);
  else snprintf(b, sizeof b, "%ldh %ldm", t / 3600, t / 60 % 60);
  return b;
}
static std::string tasks(int n) { return std::to_string(n) + (n == 1 ? " task" : " tasks"); }
static Card card(const Session& s, Millis now, bool finish) {  // finish: its moment, large on the screen
  Card c;
  c.name = s.project.empty() ? "Your project" : s.project;
  if (!s.waits.empty()) { c.title = "Needs you"; c.tone = Tone::Ask; c.icon = Icon::Ask; }
  else if (s.state == Session::State::Finished && s.busy() && !finish) {
    c.title = "Working"; c.note = tasks(s.tasks) + " still running"; c.brief = tasks(s.tasks); c.act = Act::Tool; c.number = clockwork(now - s.since);
  } else switch (s.state) {
    case Session::State::Working: c.title = "Working"; c.note = doing(s.activity); c.brief = brief(s.activity); c.act = act(s.activity); c.number = clockwork(now - s.since); break;
    case Session::State::Finished: c.title = "Finished"; c.tone = Tone::Good; c.icon = Icon::Tick; break;
    case Session::State::Stopped: c.title = "Stopped"; c.tone = Tone::Calm; c.icon = Icon::Stop; break;
    case Session::State::Failed: c.title = shortReason(s.error); c.note = reason(s.error); c.tone = Tone::Bad; c.icon = Icon::Cross; break;
  }
  if (c.brief.empty()) c.brief = c.title;
  return c;
}

// --- Messages and settings

void Claude::begin(Platform& p) {
  platform_ = &p;
  JsonDocument doc;
  if (!deserializeJson(doc, p.load("claude"))) changeSettings(doc.as<JsonObjectConst>());
}

bool Claude::message(const Computer& from, JsonObjectConst m, Millis now) {
  static const struct { const char* word; Kind kind; } KINDS[] = {
      {"prompt", Kind::Prompt}, {"tool", Kind::Tool}, {"batch_done", Kind::BatchDone}, {"question", Kind::Question}, {"approval", Kind::Approval},
      {"finished", Kind::Finished}, {"stopped", Kind::Stopped}, {"error", Kind::Error}, {"helper_done", Kind::HelperDone}, {"ended", Kind::Ended}};
  names_[from.id] = from.name;
  std::string word = m["event"] | "";
  if (word == "test") { test(from.name, now); return true; }
  auto kind = std::find_if(std::begin(KINDS), std::end(KINDS), [&](auto& k) { return word == k.word; });
  Event e;
  e.computer = from.id;
  e.session = cleanText(m["session"] | "", 40);
  e.at = m["at"] | int64_t(0);
  if (kind == std::end(KINDS) || e.session.empty() || e.at <= 0) return false;
  e.kind = kind->kind;
  e.turn = cleanText(m["turn"] | "", 40);
  e.agent = cleanText(m["agent"] | "", 40);
  e.project = cleanText(m["project"] | "", 40);
  e.activity = cleanText(m["activity"] | "", 10);
  e.error = cleanText(m["error"] | "", 24);
  e.tasks = std::clamp(m["tasks"] | 0, 0, 99);
  Sessions::News news = sessions_.handle(e, now);
  if (news != Sessions::News::None) tested_ = false;  // a real alert replaces a test at once
  switch (news) {
    case Sessions::News::NeedsYou: askedAt_ = now; shown_.id.clear(); flasher_.ask(4); break;
    case Sessions::News::Finished:
    case Sessions::News::Failed: moments_.push_back({e.computer, e.session, now}); break;
    default: break;
  }
  return true;
}

void Claude::forget(const std::string& computer) {
  sessions_.forget(computer);
  names_.erase(computer);
}

void Claude::left(const std::string& name, Millis now) {
  left_ = name;
  leftAt_ = now;
}

void Claude::test(const std::string& from, Millis now) {
  tested_ = true;
  testAt_ = now;
  testFrom_ = from;
  flasher_.ask(2);
}

void Claude::readSettings(JsonObject out) const {
  out["flash"] = settings_.flash == FlashStyle::On ? "on" : settings_.flash == FlashStyle::Gentle ? "gentle" : "off";
  out["quiet"] = settings_.quiet;
  char t[8];
  snprintf(t, sizeof t, "%02d:%02d", settings_.from / 60 % 24, settings_.from % 60); out["quiet_from"] = t;
  snprintf(t, sizeof t, "%02d:%02d", settings_.to / 60 % 24, settings_.to % 60); out["quiet_to"] = t;
  out["keep_minutes"] = settings_.keep;
}

static int minutes(const std::string& t) {
  if (t.size() != 5 || t[2] != ':') return -1;
  for (int i : {0, 1, 3, 4}) if (t[i] < '0' || t[i] > '9') return -1;
  int h = (t[0] - '0') * 10 + t[1] - '0', m = (t[3] - '0') * 10 + t[4] - '0';
  return h < 24 && m < 60 ? h * 60 + m : -1;
}

const char* Claude::changeSettings(JsonObjectConst in) {
  Settings s = settings_;
  if (!in["flash"].isNull()) {
    std::string f = in["flash"] | "";
    if (f != "on" && f != "gentle" && f != "off") return "Flash can be on, gentle or off.";
    s.flash = f == "on" ? FlashStyle::On : f == "gentle" ? FlashStyle::Gentle : FlashStyle::Off;
  }
  if (!in["quiet"].isNull()) s.quiet = in["quiet"] | false;
  if (!in["quiet_from"].isNull()) s.from = minutes(in["quiet_from"] | "");
  if (!in["quiet_to"].isNull()) s.to = minutes(in["quiet_to"] | "");
  if (s.from < 0 || s.to < 0) return "Quiet hours need times such as 22:00.";
  if (!in["keep_minutes"].isNull()) s.keep = in["keep_minutes"] | 0;
  if (s.keep != 1 && s.keep != 5 && s.keep != 15) return "Finished sessions can stay for 1, 5 or 15 minutes.";
  Settings old = settings_;
  settings_ = s;
  JsonDocument doc;
  readSettings(doc.to<JsonObject>());
  std::string text;
  serializeJson(doc, text);
  if (platform_->load("claude") != text && !platform_->save("claude", text)) { settings_ = old; return "The screen couldn't save that."; }
  return nullptr;
}

const Packed& Claude::pageSection() const { return CLAUDE_PAGE; }
const Packed& Claude::helper(bool windows) const { return windows ? HELPER_PS1 : HELPER_SH; }

// --- Deciding what to show

bool Claude::quietNow() const {
  int m = platform_->minuteOfDay();
  if (!settings_.quiet || m < 0 || settings_.from == settings_.to) return false;
  return settings_.from < settings_.to ? m >= settings_.from && m < settings_.to : m >= settings_.from || m < settings_.to;
}

std::string Claude::nameOf(const std::string& computer) const {
  auto it = names_.find(computer);
  return it == names_.end() ? "" : it->second;
}

void Claude::fill(const Session& s, Millis now) {
  view_.project = s.project.empty() ? "Your project" : s.project;
  view_.computer = nameOf(s.computer);
  view_.elapsed = now - s.since;
  switch (s.state) {
    case Session::State::Working: view_.title = "Working"; view_.detail = doing(s.activity); break;
    case Session::State::Finished:
      view_.title = s.busy() && shown_.id.empty() ? "Working" : "Finished";
      view_.detail = s.tasks == 0 ? "" : tasks(s.tasks) + " still running";
      break;
    case Session::State::Stopped: view_.title = "Stopped"; view_.detail = "You stopped it"; break;
    case Session::State::Failed: view_.title = "Error"; view_.detail = reason(s.error); break;
  }
}

const View& Claude::update(Millis now) {
  sessions_.expire(now, settings_.keep * Millis(60000) + MOMENT);  // its large moment comes first
  view_ = View();
  view_.dim = quietNow();

  const Session* asking = nullptr;
  const Wait* oldest = nullptr;
  for (const Session& s : sessions_.all()) for (const Wait& w : s.waits) {
    view_.waiting++;
    if (!oldest || w.since < oldest->since) { oldest = &w; asking = &s; }
  }

  // Finishes and errors take turns. One is dropped if its session has moved on, or it is old news.
  auto over = [&](const Moment& m) {
    const Session* s = m.id.empty() ? nullptr : sessions_.find(m.computer, m.id);
    return !s || (s->state != Session::State::Finished && s->state != Session::State::Failed);
  };
  moments_.erase(std::remove_if(moments_.begin(), moments_.end(), [&](const Moment& m) { return over(m) || now - m.at >= STALE; }), moments_.end());
  if (over(shown_) || now - shown_.at >= MOMENT) shown_.id.clear();
  // A new request gets the screen to itself first. After that, a finish may interrupt the quiet reminder.
  bool freshAsk = oldest && now - askedAt_ < MOMENT;
  if (shown_.id.empty() && !moments_.empty() && !freshAsk) {
    shown_ = moments_.front();
    shown_.at = now;
    moments_.erase(moments_.begin());
    bool bad = sessions_.find(shown_.computer, shown_.id)->state == Session::State::Failed;
    flasher_.ask(bad ? 3 : 2, bad ? 850 : 640);
  }

  const Session* main = nullptr;  // the one that gets the large part of the screen
  if (now - leftAt_ >= TEST) left_.clear();
  if (tested_ && now - testAt_ < TEST) {
    view_.scene = Scene::Test;
    view_.title = "Connected";
    view_.computer = testFrom_;
  } else if (!shown_.id.empty()) {
    const Session& s = *(main = sessions_.find(shown_.computer, shown_.id));
    fill(s, now);
    view_.scene = s.state == Session::State::Failed ? Scene::Error : Scene::Finished;
  } else if (oldest) {
    fill(*asking, now);
    std::vector<std::pair<Millis, const Session*>> need;
    for (const Session& s : sessions_.all()) if (!s.waits.empty()) need.push_back({s.waits[0].since, &s});
    std::sort(need.begin(), need.end(), [](auto& a, auto& b) { return a.first < b.first; });
    main = need[size_t((now - need[0].first) / TURN) % need.size()].second;  // they take turns, longest wait first
    if (!flasher_.waiting() && flasher_.quietFor(now) >= REMIND) flasher_.ask(2);  // never in place of a new request's own flashes
    view_.scene = Scene::NeedsYou;
    view_.title = "Needs you";
    view_.detail = oldest->question ? "Has a question for you" : wants(oldest->activity);
    view_.elapsed = now - oldest->since;
  } else if (!left_.empty()) {  // only news, so never in place of an alert, and without flashing
    view_.scene = Scene::Left;
    view_.title = "Disconnected";
    view_.computer = left_;
  } else if (!sessions_.all().empty()) {
    const std::vector<Session>& all = sessions_.all();
    size_t i = 0;
    while (i < all.size() && (all[i].id != tourId_ || all[i].computer != tourComputer_)) i++;
    if (i == all.size()) { i = 0; tourAt_ = now; }
    else if (now - tourAt_ >= TOUR) { i = (i + 1) % all.size(); tourAt_ = now; }
    tourId_ = all[i].id;
    tourComputer_ = all[i].computer;
    fill(all[i], now);
    view_.scene = Scene::Working;
    view_.index = int(i) + 1;
    view_.count = int(all.size());
  }

  view_.alert = view_.scene == Scene::NeedsYou || view_.scene == Scene::Finished || view_.scene == Scene::Error || view_.scene == Scene::Test;
  if (!view_.alert) flasher_.cancel();
  show_ = Show();
  show_.pulse = flasher_.at(now, settings_.flash, !view_.dim);
  view_.flash = show_.pulse.fill * (show_.pulse.gentle ? Pulse::SOFT : 1);
  if (!view_.alert || (view_.scene != Scene::NeedsYou && flasher_.quietFor(now) > RINGS)) show_.pulse.ring = -1;
  lay(main, now);
  return view_;
}

// Everything active, for the design to draw
void Claude::lay(const Session* main, Millis now) {
  auto put = [&](const Session& s) { show_.cards.push_back(card(s, now, &s == main && !shown_.id.empty())); };
  if (view_.scene == Scene::Test) {
    show_.layout = Show::Layout::Alert;
    show_.occasion = Show::Occasion::Linked;
    Card c;
    c.name = testFrom_; c.title = c.brief = "Connected"; c.tone = Tone::Good; c.icon = Icon::Tick;
    show_.cards.push_back(c);
    return;
  }
  if (view_.scene == Scene::Left) { show_.title = view_.title; show_.note = left_; return; }
  const std::vector<Session>& all = sessions_.all();
  if (all.empty()) { show_.title = "Ready"; show_.occasion = Show::Occasion::Idle; return; }
  show_.count = std::to_string(all.size()) + (all.size() == 1 ? " session" : " sessions");
  if (main) put(*main);
  auto rank = [](const Session& s) { return !s.waits.empty() ? 0 : s.state == Session::State::Failed ? 1 : 2; };
  int need = 0;
  for (int k = 0; k < 3; k++) for (const Session& s : all) if (rank(s) == k) { need += k == 0; if (&s != main) put(s); }
  if (main) {
    show_.layout = Show::Layout::Alert;
    show_.cards[0].note = view_.detail;
    if (need > 1 && !main->waits.empty()) show_.cards[0].title = std::to_string(need) + " need you";
  } else if (all.size() > 1 || (all[0].state == Session::State::Finished && !all[0].busy())) show_.layout = Show::Layout::List;  // a finish is large only once
  else if (all[0].busy()) show_.layout = Show::Layout::One;
  else if (all[0].state == Session::State::Stopped) { show_.title = "Stopped"; show_.note = show_.cards[0].name; }
  else show_.layout = Show::Layout::Alert;  // an error stays up, without flashing
}

void Claude::describe(JsonObject out) const {
  static const char* SCENES[] = {"idle", "working", "finished", "needs_you", "error", "test", "left"};
  const View& v = view_;
  out["scene"] = SCENES[int(v.scene)];
  out["title"] = v.title; out["project"] = v.project; out["computer"] = v.computer; out["detail"] = v.detail;
  out["elapsed"] = v.elapsed;
  out["index"] = v.index; out["count"] = v.count; out["waiting"] = v.waiting;
  out["flash"] = v.flash; out["dim"] = v.dim;
  static const char* LAYOUTS[] = {"message", "one", "alert", "list"};
  out["layout"] = LAYOUTS[int(show_.layout)];
  JsonArray cards = out["cards"].to<JsonArray>();
  for (const Card& c : show_.cards) { JsonObject o = cards.add<JsonObject>(); o["name"] = c.name; o["title"] = c.title; o["number"] = c.number; }
  // The same thing as plain text, for the settings page.
  std::string t;
  auto line = [&](const std::string& s) { if (!s.empty()) t += s + "\n"; };
  if (v.scene == Scene::Idle) t = "(idle)\n";
  line(v.title); line(v.project); line(v.computer); line(v.detail);
  if (v.elapsed >= 0) {
    long s = long(v.elapsed / 1000);
    char b[32];
    snprintf(b, sizeof b, "%ld:%02ld", s / 60, s % 60);
    line(b);
  }
  if (v.count > 1) line(std::to_string(v.index) + " of " + std::to_string(v.count));
  if (v.waiting > 1) line(std::to_string(v.waiting) + " need you");
  if (v.dim) line("(dimmed for quiet hours)");
  if (v.flash > 0) line("*** FLASH ***");
  out["text"] = t;
}

}  // namespace ms
