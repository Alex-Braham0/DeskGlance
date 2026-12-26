"""The clock's rules, with pretend time, so hours take moments."""
import base64, json, random, re
import clock as sandbox
from check import check, run

lib = sandbox.load(sandbox.build())
AT = 1_798_000_000_000  # what the computer's own clock says when ours says 0
SEC, MIN, HOUR = 1000, 60_000, 3_600_000


class Desk:
    """A clock with one connected computer, and a hand on the time."""

    def __init__(self, saved=None, **settings):
        self.c, self.t, self.keys = sandbox.Clock(lib, saved=saved), 1000, {}
        if saved is None:
            self.keys["pc"] = self.connect("Laptop", "m1")
        if settings:
            assert self.post("/api/v1/settings", settings)[0] == 200

    def post(self, path, body=b"", **more):
        status, out, _ = self.c.request(self.t, "POST", path, body, **more)
        return status, json.loads(out)

    def connect(self, name, machine):
        code = self.post("/api/v1/code")[1]["code"]
        return self.post("/api/v1/pair", {"code": code, "computer": name, "machine": machine})[1].get("key")

    def send(self, event, session="s1", at=None, pc="pc", **more):
        m = {"event": event, "at": AT + (self.t if at is None else at), "session": session, "turn": "t1", "project": "demo", **more}
        return self.post("/api/v1/event", m, authorization="Bearer " + self.keys[pc])[0]

    def wait(self, ms, step=50):
        for _ in range(max(1, ms // step)):
            self.t += step
            v = self.c.step(self.t)
        return v

    def see(self):
        return self.c.step(self.t)


def flashes(d):
    """Whether it is flashing, or starts to within half a second."""
    return max(d.wait(50)["flash"] for _ in range(10)) > 0.9


def life_of_a_turn():
    d = Desk()
    check("idle at first", d.see()["scene"] == "idle")
    d.send("prompt")
    v = d.see()
    check("working", (v["scene"], v["title"], v["project"], v["computer"], v["detail"]) == ("working", "Working", "demo", "Laptop", "Thinking"), v)
    d.send("tool", activity="command")
    v = d.wait(5000)
    check("activity and timer", v["detail"] == "Running a command" and 4900 <= v["elapsed"] <= 5100, v)
    d.send("batch_done")
    check("the timer covers the whole turn", d.see()["elapsed"] >= 4900)
    d.send("finished")
    v = d.see()
    check("finished, flashing", v["scene"] == "finished" and flashes(d), v)
    check("still finished after 9 s", d.wait(9000)["scene"] == "finished")
    v = d.wait(1500)
    check("then a small line, not large again", v["scene"] == "working" and v["title"] == "Finished" and v["layout"] == "list" and len(v["cards"]) == 1, v)
    check("still there after a minute", d.wait(58 * SEC)["title"] == "Finished")
    check("then gone, back to ready", d.wait(2 * SEC)["scene"] == "idle")


def clearing():
    """What needs you stays until it is dealt with. What is only news goes away by itself."""
    d = Desk()
    for s in "abcde": d.send("prompt", s); d.send("finished", s)
    check("many finishes in a row all clear", d.wait(71 * SEC)["scene"] == "idle", d.see())
    d.send("prompt"); d.send("finished"); d.wait(40 * SEC); d.send("batch_done", agent="h1"); d.send("helper_done", agent="h1"); d.send("tool", agent="h2")
    check("a helper's late message doesn't keep a finish up", d.wait(31 * SEC)["scene"] == "idle", d.see())
    d.send("prompt", turn="t2"); d.send("finished", turn="t2"); d.wait(30 * SEC); d.send("prompt", turn="t3")
    check("carrying on turns it back to working", d.wait(5 * MIN, 1000)["title"] == "Working", d.see())
    d.send("stopped", turn="t3")
    check("a stop shows for a moment", d.wait(9 * SEC)["title"] == "Stopped")
    check("and goes", d.wait(1 * SEC)["scene"] == "idle")
    d.send("prompt", turn="t4"); d.send("error", turn="t4", error="rate_limit")
    v = d.wait(14 * MIN, 1000)
    check("an error stays, as it may need you", v["title"] == "Error" and v["layout"] == "alert", v)
    d.send("prompt", turn="t5")
    check("until you carry on", d.see()["title"] == "Working", d.see())
    d.send("error", turn="t5", error="rate_limit")
    check("or for 15 minutes", d.wait(15 * MIN, 1000)["scene"] == "idle")
    d.send("prompt", turn="t6"); d.send("finished", turn="t6", tasks=2)
    check("a finish with background work is still a finish", d.see()["title"] == "Finished" and d.see()["cards"][0]["title"] == "Finished", d.see())
    v = d.wait(5 * MIN, 1000)
    check("then shows as working", (v["title"], v["detail"], v["layout"], v["cards"][0]["title"]) == ("Working", "2 tasks still running", "one", "Working"), v)
    d.send("finished", turn="t7")
    check("until that ends too", d.wait(71 * SEC)["scene"] == "idle", d.see())
    d.send("prompt", turn="t8"); d.send("finished", turn="t8", tasks=1)
    check("background work that never ends goes after 30 minutes", d.wait(29 * MIN, 1000)["title"] == "Working" and d.wait(1 * MIN, 1000)["scene"] == "idle")
    d.send("prompt", turn="t9"); d.wait(31 * MIN, 1000)
    check("so does a session that went silent", d.see()["scene"] == "idle")
    d.send("batch_done", turn="t9")
    check("but it comes back when it speaks", d.see()["title"] == "Working")
    d.send("approval", turn="t9")
    check("a request outlasts them all", d.wait(3 * HOUR, 5000)["scene"] == "needs_you")
    d = Desk(keep_minutes=15); d.send("prompt"); d.send("finished")
    check("the setting keeps a finish longer", d.wait(15 * MIN, 1000)["title"] == "Finished" and d.wait(11 * SEC)["scene"] == "idle")


def testing():
    d = Desk()
    d.post("/api/v1/test")
    v = d.see()
    check("a test shows and flashes", v["scene"] == "test" and flashes(d), v)
    d.wait(1000); d.send("approval")
    check("a real alert replaces it at once", d.see()["scene"] == "needs_you")
    d.send("batch_done"); d.post("/api/v1/test")
    check("a test ends by itself", d.wait(5100)["scene"] == "working")


def needing_you():
    d = Desk()
    d.send("prompt"); d.send("tool", activity="command"); d.send("approval", activity="command")
    v = d.see()
    check("needs you", v["scene"] == "needs_you" and v["detail"] == "Wants to run a command" and flashes(d), v)
    v = d.wait(3000)
    check("a quiet reminder, no more flashing", v["scene"] == "needs_you" and v["flash"] == 0)
    lit = [d.wait(50)["flash"] > 0.5 for _ in range(1200)]
    check("two reminder flashes every 20 seconds, and no others", sum(b and not a for a, b in zip(lit, lit[1:])) == 6, sum(lit))
    d.send("tool", activity="read")
    check("another tool starting doesn't hide it", d.see()["scene"] == "needs_you")
    d.send("batch_done")
    check("clears once Claude moves on", d.see()["scene"] == "working")
    d.send("question")
    check("question", d.see()["detail"] == "Has a question for you")
    d.wait(100); d.send("question")
    check("announced twice, counted once", d.see()["waiting"] == 1)
    d.wait(5000); d.send("stopped")
    v = d.see()
    check("stopping it clears it without an alert", v["scene"] == "working" and v["title"] == "Stopped" and v["flash"] == 0, v)


def several():
    d = Desk()
    d.keys["pc2"] = d.connect("Desktop", "m2")
    d.send("approval", "a", project="one"); d.wait(2000)
    d.send("approval", "b", project="two", pc="pc2")
    v = d.see()
    check("longest wait first, with a count", v["project"] == "one" and v["waiting"] == 2, v)
    d.send("batch_done", "a")
    v = d.see()
    check("then the next", v["project"] == "two" and v["computer"] == "Desktop" and v["waiting"] == 1, v)
    d.wait(12000)
    d.send("finished", "a", project="one", turn="t2")
    v = d.see()
    check("a finish shows even while something waits", v["scene"] == "finished" and v["waiting"] == 1 and flashes(d), v)
    d.send("approval", "c", project="three")
    check("a new request takes over at once", d.see()["scene"] == "needs_you")
    d.send("batch_done", "b", pc="pc2", project="two"); d.send("batch_done", "c", project="three")
    seen = [d.wait(500)["project"] for _ in range(80)]
    check("sessions take turns", {"one", "two", "three"} <= set(seen), set(seen))
    d.send("prompt", "a", pc="pc2", project="other")
    seen = [(v["computer"], v["project"]) for v in (d.wait(500) for _ in range(80))]
    check("the same ID on two computers stays apart", ("Desktop", "other") in seen and ("Laptop", "one") in seen, set(seen))
    d = Desk()
    for s in "abc":
        d.send("prompt", s, project=s); d.send("finished", s, project=s)
    seen = []
    for _ in range(62):
        v = d.wait(500)
        if v["scene"] == "finished" and v["project"] not in seen: seen.append(v["project"])
    check("three finishes each get a turn", seen == ["a", "b", "c"], seen)


def together():
    """Every active session is there at once, most important first."""
    d = Desk()
    check("nothing running: ready", d.see()["layout"] == "message" and not d.see()["cards"])
    d.send("prompt", "a", project="one")
    check("one session has the screen to itself", (d.see()["layout"], len(d.see()["cards"])) == ("one", 1))
    for n, p in (("b", "two"), ("c", "three"), ("e", "four")): d.send("prompt", n, project=p)
    d.wait(65000)
    v = d.see()
    check("four show at once, each with its own time", v["layout"] == "list" and [c["name"] for c in v["cards"]] == ["one", "two", "three", "four"] and all(c["number"] == "1:05" for c in v["cards"]), v)
    d.send("approval", "c", project="three")
    v = d.see()
    check("the one that needs you is large, and the rest stay", v["layout"] == "alert" and v["cards"][0] == {"name": "three", "title": "Needs you", "number": ""} and len(v["cards"]) == 4, v)
    d.wait(1000); d.send("approval", "a", project="one")
    names = {(d.wait(500)["cards"][0]["name"], d.see()["cards"][0]["title"]) for _ in range(20)}
    check("two that need you take turns", names == {("one", "2 need you"), ("three", "2 need you")}, names)
    d.send("batch_done", "a", project="one"); d.send("batch_done", "c", project="three"); d.send("error", "e", project="four", error="rate_limit")
    v = d.see()
    check("an error says why in short", v["cards"][0]["title"] == "Usage limit" and flashes(d), v)
    v = d.wait(11000)
    check("then goes to the top of the list", v["layout"] == "list" and v["cards"][0]["name"] == "four" and len(v["cards"]) == 4, v)


def out_of_order():
    d = Desk()
    d.send("prompt"); d.wait(20000)
    d.send("batch_done", at=d.t); d.send("finished", at=d.t + 20); d.send("approval", at=d.t + 35)  # recorded from a real session
    check("a request that lands after its finish is ignored", d.see()["scene"] == "finished", d.see())
    d.wait(3000); d.send("tool", at=d.t - 3010, activity="read")
    check("so is a late tool", d.see()["scene"] == "finished")
    d.wait(10000); d.send("prompt", turn="t2", at=d.t); d.send("finished", turn="t1", at=d.t - 30)
    check("an old finish can't end a new turn", d.see()["title"] == "Working", d.see())
    d.send("error", turn="t3", at=d.t + 5, error="rate_limit"); d.send("prompt", turn="t3", at=d.t + 7)  # also recorded
    v = d.see()
    check("a prompt that lands after its error is ignored", v["scene"] == "error" and v["detail"] == "Usage limit reached", v)
    d.wait(20000)
    d.send("approval", turn="t4", at=d.t); d.send("batch_done", turn="t4", at=d.t - 500)
    check("an earlier batch can't clear a new request", d.see()["scene"] == "needs_you")
    d.send("tool", turn="t4", at=d.t + 1, activity="read"); d.send("approval", turn="t4", at=d.t - 1)
    check("a request just behind its tool still counts", d.see()["scene"] == "needs_you")
    d.send("ended", at=d.t + 50); d.send("finished", turn="t4", at=d.t + 40)
    check("a session that ended stays ended", d.see()["scene"] == "idle")
    d.wait(20000); d.send("prompt", turn="t5")
    check("until it is resumed", d.see()["scene"] == "working")
    d.send("finished", turn="t5"); d.wait(3000); d.send("tool", turn="t5", activity="edit")
    check("a turn that carries on after its finish shows as working", d.see()["title"] == "Working", d.see())
    d.send("prompt", turn="t6", at=d.t - HOUR)
    check("a computer whose clock goes back an hour still works", d.send("finished", turn="t6", at=d.t - HOUR + 9) == 200 and d.see()["scene"] == "finished", d.see())


def helpers():
    d = Desk()
    d.send("prompt"); d.send("tool", activity="helper"); d.send("approval", agent="h1", activity="command")
    check("a helper can need you", d.see()["scene"] == "needs_you")
    d.send("batch_done", agent="h2")
    check("a different helper doesn't clear it", d.see()["scene"] == "needs_you")
    d.send("batch_done")
    check("nor does the session itself", d.see()["scene"] == "needs_you")
    d.wait(1000); d.send("batch_done", agent="h1")
    check("that helper does", d.see()["scene"] == "working")
    d.send("finished", tasks=1); d.wait(500); d.send("approval", agent="h1", activity="edit", at=d.t)
    check("a background helper can need you after the finish", d.see()["scene"] == "needs_you")
    d.send("finished", tasks=1, turn="t2")
    d.wait(11000)
    check("and a finish that leaves it running keeps the request", d.wait(11000)["scene"] == "needs_you")
    d.send("helper_done", agent="h1"); d.send("batch_done", agent="h1")
    v = d.see()
    check("until the helper ends", v["scene"] == "working" and v["detail"] == "1 task still running", v)


def count(d, ms):
    """How many flashes begin in that time, seen every 10 ms, and the most in any one second."""
    starts, lit = [], False
    for _ in range(ms // 10):
        f = d.wait(10, 10)["flash"] > 0
        if f and not lit: starts.append(d.t)
        lit = f
    return len(starts), max([sum(a <= b < a + 1000 for b in starts) for a in starts] or [0])


def how_many():
    """The agreed number of flashes for each alert, first time and later."""
    for style, want in (("on", {"approval": 4, "question": 4, "finished": 2, "error": 3}), ("gentle", {"approval": 2, "question": 2, "finished": 2, "error": 2})):
        for event, n in want.items():
            d = Desk(flash=style)
            d.send("prompt")
            d.wait(1000)
            d.send(event, activity="command")
            got = count(d, 15000)
            check(f"the first {event} flashes {n} times ({style})", got[0] == n and got[1] <= 2, got)
            d.send("prompt", turn="t2")
            d.wait(30000)
            d.send(event, activity="command", turn="t2")
            got = count(d, 15000)
            check(f"a later {event} flashes {n} times ({style})", got[0] == n and got[1] <= 2, got)
    d = Desk()
    d.send("prompt"); d.send("prompt", "s2"); d.wait(1000); d.send("finished", "s2"); d.wait(500); d.send("approval")
    got = count(d, 15000)
    check("a request straight after a finish still gets its four", got[0] in (4, 5, 6) and got[1] <= 2, got)
    d = Desk()
    d.send("approval")
    got = count(d, 60000)
    check("then two more every 20 seconds", got == (4 + 2 + 2, 2), got)


def flashing():
    for style, quiet in (("on", False), ("gentle", False), ("off", False), ("on", True)):
        d = Desk(flash=style, quiet=quiet, quiet_from="22:00", quiet_to="07:00")
        d.c.set(minute=23 * 60)
        starts, lit, top = [], False, 0
        for n in range(6000):  # a minute of alerts piling in, seen every 10 ms
            d.t += 10
            if n % 17 == 0:
                d.send(random.choice(["finished", "approval", "batch_done"]), str(n % 7), turn=str(n))
            v = d.see()
            top = max(top, v["flash"])
            if v["flash"] and not lit: starts.append(d.t)
            lit = bool(v["flash"])
        check(f"never over two flashes a second ({style})", all(b - a >= 1000 for a, b in zip(starts, starts[2:])))
        check(f"flash setting obeyed ({style}, quiet {quiet})", (top == 0) == (style == "off" or quiet) and (style != "gentle" or 0 < top <= 0.46), top)
        check("dimmed only in quiet hours", v["dim"] == quiet)
    d = Desk(quiet=True, quiet_from="22:00", quiet_to="07:00")
    dim = {}
    for m in (-1, 0, 6 * 60 + 59, 7 * 60, 12 * 60, 22 * 60):
        d.c.set(minute=m); dim[m] = d.see()["dim"]
    check("quiet hours run past midnight, and wait for the time to be known",
          dim == {-1: False, 0: True, 419: True, 420: False, 720: False, 1320: True}, dim)


def forgetting():
    d = Desk(keep_minutes=5)
    d.send("prompt", "crashed"); d.send("approval", "waiting"); d.send("prompt", "done"); d.send("finished", "done")
    d.wait(6 * MIN, 1000); d.send("batch_done", "nothing-known", agent="x")
    d.t += 2 * HOUR
    check("a crashed session goes; a request stays", d.see()["scene"] == "needs_you")
    d.t += 6 * HOUR
    check("but not for ever", d.see()["scene"] == "idle")


def connecting():
    d = Desk()
    code = d.post("/api/v1/code")[1]["code"]
    check("a wrong code is refused", d.post("/api/v1/pair", {"code": "WRONG2"})[0] == 403)
    check("spaces and small letters are fine", d.post("/api/v1/pair", {"code": code[:3].lower() + " " + code[3:], "computer": "Two", "machine": "m2"})[0] == 200)
    check("a code works once", d.post("/api/v1/pair", {"code": code})[0] == 403)
    code = d.post("/api/v1/code")[1]["code"]
    d.t += 10 * MIN
    check("and for ten minutes", d.post("/api/v1/pair", {"code": code})[0] == 403)
    code = d.post("/api/v1/code")[1]["code"]
    for _ in range(5): d.post("/api/v1/pair", {"code": "WRONG2"})
    check("five wrong guesses cancel it", d.post("/api/v1/pair", {"code": code})[0] == 403)
    check("no code, no guessing an empty one", d.post("/api/v1/pair", {"code": ""})[0] == 403)
    old = d.keys["pc"]
    d.keys["pc"] = d.connect("Laptop again", "m1")
    names = [c["name"] for c in d.post("/api/v1/test")[1]["computers"]]
    check("connecting again replaces the old entry", sorted(names) == ["Laptop again", "Two"], names)
    check("and its old key stops working", d.post("/api/v1/event", {"event": "test"}, authorization="Bearer " + old)[0] == 401)
    for i in range(6): d.connect(f"n{i}", f"x{i}")
    code = d.post("/api/v1/code")[1]["code"]
    check("a ninth computer is refused with a reason", d.post("/api/v1/pair", {"code": code, "machine": "new"})[0] == 409)
    check("a full clock still lets a known one reconnect", d.post("/api/v1/pair", {"code": code, "machine": "x1", "computer": "n1"})[0] == 200)
    d.send("approval")
    status = json.loads(d.c.request(d.t, "GET", "/api/v1/status")[1])
    check("keys are never shown", d.keys["pc"] not in json.dumps(status) and "key" not in status["computers"][0])
    after = Desk(saved=d.c.saved()); after.keys = d.keys
    check("connections survive a restart", after.send("prompt") == 200 and after.see()["computer"] == "Laptop again")
    mine = next(c["id"] for c in status["computers"] if c["name"] == "Laptop again")
    d.c.request(d.t, "DELETE", "/api/v1/computers?id=" + mine)
    check("disconnecting on the page removes its sessions and access", d.wait(6000)["scene"] == "idle" and d.send("prompt") == 401)
    d.c.set(storage_full=True)
    code = d.post("/api/v1/code")[1]["code"]
    check("nothing half-saved when storage fails", d.post("/api/v1/pair", {"code": code, "machine": "x2"})[0] == 409 and d.post("/api/v1/settings", {"name": "Half", "flash": "off"})[0] >= 400
          and "Half" not in d.c.request(d.t, "GET", "/api/v1/status")[1].decode() and '"off"' not in d.c.request(d.t, "GET", "/api/v1/status")[1].decode())


def whole():
    """Pages and programs are kept compressed and sent in pieces, so compare them with what they were made from."""
    d = Desk()
    source = lambda f: (sandbox.HERE.parent / "firmware/lib" / f).read_bytes().replace(b"\r\n", b"\n")
    page = source("ms_core/page.html").replace(b"<!--product-->\n", source("ms_claude/page_section.html")).replace(b'<script src="page.js"></script>', b"<script>\n" + source("ms_core/page.js") + b"</script>")
    for look, style in (("neutral", "ms_core/neutral_page.css"), ("glass", "ms_glass/glass_page.css"), ("desktop", "ms_desktop/desktop_page.css")):
        got = sandbox.Clock(lib, look=look).request(0, "GET", "/")[1]
        check(f"the page is exactly its sources, with the {look} look", got == page.replace(b"<!--style-->\n", source("ms_core/page.css") + source(style)))
    asked = set(re.findall(rb' name="(\w+)"', page)) - {b"viewport", b"os"}
    known = set(json.loads(d.c.request(d.t, "GET", "/api/v1/status")[1])["settings"]) - {"has_password"} | {"password"}
    check("the page offers every setting there is, and no others", {a.decode() for a in asked} == known, (asked, known))
    for kind in ("ps1", "sh"):
        got = d.c.request(d.t, "GET", f"/connect/{d.post('/api/v1/code')[1]['code']}.{kind}")[1]
        check(f"the {kind} program is whole, with its start and end", source(f"ms_claude/helper/deskglance.{kind}") in got and got.startswith(b"$folder" if kind == "ps1" else b"set -e") and got.endswith(b"\n"), got[-200:])


def safety():
    d = Desk()
    r = d.c.request
    bearer = "Bearer " + d.keys["pc"]
    check("other websites can't change anything", r(d.t, "POST", "/api/v1/settings", {"name": "x"}, origin="http://evil.example")[0] == 403)
    check("or reach in under another name", r(d.t, "GET", "/api/v1/status", host="evil.example")[0] == 403)
    check("or use a computer's key", r(d.t, "POST", "/api/v1/event", {"event": "test"}, bearer, origin="http://evil.example")[0] == 403)
    check("the clock's own page can", r(d.t, "POST", "/api/v1/test", origin="http://" + d.c.address)[0] == 200)
    check("its name works too", r(d.t, "GET", "/api/v1/status", host="deskglance-a00001.local")[0] == 200)
    check("no key, no events", r(d.t, "POST", "/api/v1/event", {"event": "test"})[0] == 401 and r(d.t, "POST", "/api/v1/event", {"event": "test"}, "Bearer ")[0] == 401)
    check("a password locks the page", d.post("/api/v1/settings", {"password": "pass:wörd"})[0] == 200 and r(d.t, "GET", "/")[0] == 401)
    basic = lambda p: "Basic " + base64.b64encode(("me:" + p).encode()).decode()
    check("the right one opens it", r(d.t, "GET", "/", authorization=basic("pass:wörd"))[0] == 200 and r(d.t, "GET", "/", authorization=basic("no"))[0] == 401)
    check("computers carry on without it", d.send("prompt") == 200)
    d = Desk()
    for bad in ({"brightness": 200}, {"flash": "strobe"}, {"quiet_from": "25:00"}, {"keep_minutes": 7}, {"name": "  "}, {"timezone": ""}):
        s = d.post("/api/v1/settings", {"name": "Changed", **bad} if "name" not in bad else bad)
        check(f"bad setting refused in words: {bad}", s[0] == 400 and s[1]["message"] and "Changed" not in d.c.request(d.t, "GET", "/api/v1/status")[1].decode(), s)
    d.post("/api/v1/settings", {"name": "Desk", "flash": "gentle", "keep_minutes": 15})
    s = json.loads(Desk(saved=d.c.saved()).c.request(0, "GET", "/api/v1/status")[1])["settings"]
    check("settings survive a restart", (s["name"], s["flash"], s["keep_minutes"]) == ("Desk", "gentle", 15), s)


def words():
    """Every kind of activity, request and error is said in plain words, in full and in short."""
    d = Desk()
    d.send("prompt")
    for activity, says, wants in (("command", "Running a command", "Wants to run a command"), ("read", "Reading files", "Wants to read files"), ("edit", "Editing files", "Wants to edit files"),
                                  ("web", "Searching the web", "Wants to use the web"), ("helper", "Using a helper", "Wants to use a tool"), ("other", "Using a tool", "Wants to use a tool")):
        d.send("tool", activity=activity)
        check(f"{activity}, at work", d.see()["detail"] == says, d.see())
        d.send("approval", activity=activity)
        check(f"{activity}, asking", d.see()["detail"] == wants, d.see())
        d.wait(100); d.send("batch_done"); d.wait(100)
    for n, (error, says, short) in enumerate((("rate_limit", "Usage limit reached", "Usage limit"), ("billing_error", "Billing problem", "Billing"), ("account_on_hold", "Billing problem", "Billing"),
            ("authentication_failed", "Sign in again", "Sign in"), ("oauth_org_not_allowed", "Sign in again", "Sign in"), ("cloud_credential_error", "Sign in again", "Sign in"),
            ("server_error", "Claude is having trouble", "Try later"), ("max_output_tokens", "The reply got too long", "Too long"), ("model_not_found", "Model not found", "No model"), ("new_kind", "Stopped by an error", "Error"))):
        d.send("prompt", turn=f"e{n}"); d.send("error", turn=f"e{n}", error=error)
        v = d.see()
        check(f"the error {error}", (v["detail"], v["cards"][0]["title"]) == (says, short), v)
        d.wait(11 * SEC)
    d = Desk()
    d.send("prompt"); d.t += 65 * MIN; d.send("tool")
    check("a long turn is counted in hours", d.see()["cards"][0]["number"] == "1h 5m", d.see())


def crowded():
    """More sessions than there is room for."""
    d = Desk()
    d.send("approval", "asks", project="asks")
    for n in range(12): d.wait(100); d.send("prompt", f"s{n}", project=f"p{n}")
    names = {c["name"] for c in d.see()["cards"]}
    check("the quietest makes room, never the one that needs you", len(names) == 12 and "asks" in names and "p0" not in names and "p11" in names, names)


def refusals():
    """What the web address says to requests that make no sense, or come from the wrong place."""
    d = Desk()
    r = lambda *a, **k: d.c.request(d.t, *a, **k)
    bearer = "Bearer " + d.keys["pc"]
    code = d.post("/api/v1/code")[1]["code"]
    for what, status, ask in (("an unknown page", 404, ("GET", "/nothing")), ("a page asked for the wrong way", 404, ("POST", "/")), ("removing a computer that isn't there", 404, ("DELETE", "/api/v1/computers?id=nobody")),
                              ("a helper for an unknown system", 404, ("GET", f"/connect/{code}.exe")), ("a helper with no kind", 404, ("GET", f"/connect/{code}")),
                              ("settings that aren't settings", 400, ("POST", "/api/v1/settings", b"[1]")), ("broken settings", 400, ("POST", "/api/v1/settings", b"{")), ("a broken pairing", 400, ("POST", "/api/v1/pair", b"{")),
                              ("a stranger asking to disconnect", 401, ("POST", "/api/v1/disconnect", b"{}"))):
        got = r(*ask)
        check(f"{what} is refused in words", got[0] == status and json.loads(got[1])["message"], got)
    check("another website can't connect a computer", r("POST", "/api/v1/pair", {"code": code, "machine": "x"}, origin="http://evil.example")[0] == 403)
    check("nor its own page's address, as only programs do that", r("POST", "/api/v1/pair", {"code": code, "machine": "x"}, origin="http://" + d.c.address)[0] == 403)
    check("nor disconnect one", r("POST", "/api/v1/disconnect", b"{}", bearer, origin="http://evil.example")[0] == 403)
    for kind in ("ps1", "sh"):
        check(f"an old {kind} line explains itself", b"expired or was already used" in r("GET", f"/connect/AAAAAA.{kind}")[1])
    check("a code may be typed with a dash", d.post("/api/v1/pair", {"code": code[:3] + "-" + code[3:], "computer": "Dash", "machine": "m3"})[0] == 200)
    for value, status in ((4, 400), (5, 200), (100, 200), (101, 400), ("50", 400)):
        check(f"brightness {value!r}", d.post("/api/v1/settings", {"brightness": value})[0] == status)
    d.send("prompt")
    d.c.set(storage_full=True)
    check("a removal that can't be saved isn't confirmed, and changes nothing", r("POST", "/api/v1/disconnect", b"{}", bearer)[0] == 500 and d.send("prompt") == 200)
    mine = next(c["id"] for c in json.loads(r("GET", "/api/v1/status")[1])["computers"] if c["name"] == "Laptop")
    check("nor on the page", r("DELETE", "/api/v1/computers?id=" + mine)[0] == 500 and d.send("prompt") == 200)
    d.c.set(storage_full=False)
    check("a computer that disconnects is removed, with its sessions", r("POST", "/api/v1/disconnect", b"{}", bearer)[0] == 200 and d.see()["count"] == 0 and d.send("prompt") == 401
          and [c["name"] for c in json.loads(r("GET", "/api/v1/status")[1])["computers"]] == ["Dash"])
    check("asking again, as if the confirmation got lost, is confirmed by a 401 with our ID", (lambda got: got[0] == 401 and json.loads(got[1])["clock"] == "a00001")(r("POST", "/api/v1/disconnect", b"{}", bearer)))
    after = Desk(saved=d.c.saved())
    check("also after a restart", [c["name"] for c in json.loads(after.c.request(0, "GET", "/api/v1/status")[1])["computers"]] == ["Dash"])


def leaving():
    """A computer that disconnects itself is mentioned on the screen, briefly and quietly."""
    d = Desk()
    d.keys["two"] = d.connect("Studio PC", "m2")
    d.keys["three"] = d.connect("Spare", "m3")
    leave = lambda pc: d.post("/api/v1/disconnect", authorization="Bearer " + d.keys[pc])[0]
    d.send("prompt")
    leave("two")
    v = d.see()
    check("it says who disconnected", (v["scene"], v["title"], v["computer"], v["flash"]) == ("left", "Disconnected", "Studio PC", 0) and not flashes(d), v)
    check("then goes back to what was there", d.wait(5000)["scene"] == "working", d.see())
    d.send("approval")
    leave("three")
    check("it never hides something that needs you", d.see()["scene"] == "needs_you")
    d.wait(6000); d.send("batch_done")
    check("nor comes up late", d.see()["scene"] == "working", d.see())


def damaged():
    """Whatever is in storage, it starts, and can be set up afresh."""
    whole = Desk(name="Mine").c.saved()
    for what, saved in (("nonsense", {k: "{nonsense" for k in whole}), ("empty", {k: "" for k in whole}), ("the wrong kinds", {"core": "[1]", "computers": '{"a":1}', "claude": '{"flash":7,"keep_minutes":"x"}'}),
                        ("half-written computers", {"computers": '[{},{"id":"a","key":"short"},7]'}), ("cut short", {k: v[:len(v) // 2] for k, v in whole.items()})):
        d = Desk(saved=saved)
        s = json.loads(d.c.request(d.t, "GET", "/api/v1/status")[1])
        check(f"{what}: it starts as new", (s["settings"]["name"], s["settings"]["brightness"], s["settings"]["flash"], s["settings"]["keep_minutes"], s["computers"]) == ("DeskGlance", 80, "on", 1, []), s)
        d.keys["pc"] = d.connect("Again", "m1")
        check(f"{what}: and works", d.send("prompt") == 200 and d.see()["scene"] == "working")


def nonsense():
    rng = random.Random(7)
    d = Desk()
    bearer = "Bearer " + d.keys["pc"]
    good = json.dumps({"event": "tool", "at": AT, "session": "s", "turn": "t", "project": "caf\u00e9 \U0001F600", "activity": "read"}, ensure_ascii=False).encode()
    for _ in range(4000):
        b = bytearray(good)
        for _ in range(rng.randrange(1, 6)):
            b[rng.randrange(len(b))] = rng.randrange(256)
        d.c.request(d.t, "POST", "/api/v1/event", bytes(b[:rng.randrange(len(b) + 1)] if rng.random() < .3 else b), bearer)
        d.wait(50)
    check("mangled messages never upset it", d.see()["scene"] in ("idle", "working"))
    check("an oversized one is refused", d.c.request(d.t, "POST", "/api/v1/event", b"x" * 3000, bearer)[0] == 413)
    for weird in (b"", b"[]", b"null", b"{}", b"[" * 1500, b'{"event":"tool"}', b'{"event":"tool","session":{},"at":"x"}', b'{"event":"tool","session":"s","at":-5}'):
        check(f"refused: {weird[:40]}", d.c.request(d.t, "POST", "/api/v1/event", weird, bearer)[0] == 400)
    d = Desk()
    d.send("prompt", project="x" * 300 + "\n\x07")
    check("long names are cut", len(d.see()["project"]) == 40)
    d = Desk()
    kinds = ["prompt", "tool", "tool", "batch_done", "question", "approval", "finished", "stopped", "error", "helper_done", "ended"]
    for _ in range(12000):  # hours of random events
        d.t += rng.choice([5, 50, 400, 3000, 30000])
        d.send(rng.choice(kinds), str(rng.randrange(20)), at=d.t - rng.randrange(3000), turn=str(rng.randrange(4)), agent=rng.choice(["", "", "h1", "h2"]),
               activity=rng.choice(["command", "read", "?"]), tasks=rng.choice([0, 0, 2, -4, 10**12]), error="???")
        v = d.see()
        if v["count"] > 12 or (v["scene"] == "needs_you") > (v["waiting"] > 0) or v["elapsed"] < -1:
            check("random events keep it sensible", False, v)
            break
    check("random events keep it sensible", True)


if __name__ == "__main__":
    run(life_of_a_turn, clearing, testing, needing_you, several, together, out_of_order, helpers, how_many, flashing, forgetting, connecting, whole, safety, words, crowded, refusals, leaving, damaged, nonsense)
