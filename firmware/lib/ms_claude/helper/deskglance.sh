#!/bin/sh
# DeskGlance helper: tells your DeskGlance what Claude Code is doing.
# Claude Code runs this in the background for each event. It sends only the project's name, the state
# and the kind of activity. Prompts, replies, commands, file names and paths never leave this computer.
#   deskglance.sh disconnect    stop sending, tell the screen, and remove this from Claude Code
#   deskglance.sh remove        the same, without waiting for a screen that can't be reached
# Each screen has a file in clocks: <id>.txt while connected, and <id>.disconnecting from "disconnect" until the screen has
# confirmed it. Until then Claude Code's events are only a reminder to ask again. Nothing about them is sent.
umask 077
action=${1:-event}
folder=$(cd "$(dirname "$0")" && pwd)
clocks=$folder/clocks
settings=$(dirname "$folder")/settings.json

read_clock() {  # sets id, address, host and key from a file
  id= address= host= key=
  while IFS='=' read -r k v; do
    case $k in id) id=$v ;; address) address=$v ;; host) host=$v ;; key) key=$v ;; esac
  done < "$1"
}
# Sends $3 to http://$1$2, waiting $4 seconds. Sets status and reply. It all goes through a pipe, where other users can't see it.
send() {
  data=$(printf '%s' "$3" | LC_ALL=C sed 's/[\\"]/\\&/g')
  reply=$(printf 'header = "Authorization: Bearer %s"\ndata = "%s"\n' "$key" "$data" |
    curl -sS --noproxy '*' --connect-timeout "$4" -m "$4" -K - -H 'Content-Type: application/json' -w '\n%{http_code}' "http://$1$2" 2>/dev/null)
  status=${reply##*
}
  reply=${reply%
*}
  case $reply in *"\"clock\":\"$id\""*) ;; *) status=000 ;; esac  # nothing there, or something else has that address now
}
field() { printf '%s' "$reply" | sed -n "s/.*\"$1\":\"\([^\"]*\)\".*/\1/p"; }

# Picks the few fields we need out of the event, which can be megabytes long. Quotes separate the records,
# so every second one is text. Values stay escaped, exactly as they came.
pick_fields() {
  LC_ALL=C awk 'BEGIN { RS = "\""; depth = 0; text = 0; tasks = 0 }
    text {
      n = length($0); odd = 0
      while (n > 0 && substr($0, n, 1) == "\\") { odd = !odd; n-- }
      if (depth == 1) held = held $0
      if (odd) { if (depth == 1) held = held "\""; next }
      text = 0
      if (depth == 1) { if (value) { if (!(name in got)) got[name] = held } else name = held }
      next
    }
    {
      text = 1; held = ""; value = ($0 ~ /:[ \t\r\n]*$/)
      if (name == "background_tasks" && depth >= 1) {
        for (i = 1; i <= length($0); i++) {
          c = substr($0, i, 1)
          if (c == "{" || c == "[") { if (c == "{" && depth == 2) tasks++; depth++ }
          else if (c == "}" || c == "]") depth--
        }
      } else { s = $0; depth += gsub(/[{[]/, "", s); s = $0; depth -= gsub(/[]}]/, "", s) }
    }
    END {
      split("hook_event_name session_id prompt_id agent_id tool_name error cwd", want, " ")
      for (i = 1; i <= 7; i++) { v = got[want[i]]; gsub(/[\r\n]/, "", v); print v }
      print tasks
    }'
}

send_event() {
  fields=$(pick_fields)
  { read -r event; read -r session; read -r turn; read -r agent; read -r tool; read -r error; read -r cwd; read -r tasks; } <<EOF
$fields
EOF
  case $event in Interrupt|SessionEnd) send_news; return ;; esac  # Claude Code waits for these two, so do nothing else then
  gave_up=
  for file in "$clocks"/*.disconnecting; do
    [ -f "$file" ] || continue
    if [ "$(find "$file" -mtime +6 2>/dev/null)" ]; then rm -f "${file:?}" "${file:?}.off"; gave_up=1; continue; fi  # that screen isn't coming back
    every=60; [ "$(find "$file" -mmin -10 2>/dev/null)" ] && every=1  # minutes. Often at first, as a screen may only be restarting
    [ "$(find "$file.off" -mmin -$every 2>/dev/null)" ] && continue
    : > "$file.off"
    ask_to_disconnect "$file" 2 &
  done
  send_news
  wait
  nobody_left && clean_up 0
}
send_news() {
  # Milliseconds. The date command on a Mac only does whole seconds
  at=$(date +%s%3N)
  case $at in *[!0-9]*) at=$(perl -MTime::HiRes=time -e 'printf "%d", time * 1000' 2>/dev/null) || at=$(date +%s)000 ;; esac
  set -- "$clocks"/*.txt
  [ -f "$1" ] || return
  asks=
  case $tool in AskUserQuestion|ExitPlanMode) asks=1 ;; esac
  case $event in
    UserPromptSubmit) kind=prompt ;;
    PreToolUse) kind=tool; [ "$asks" ] && kind=question ;;
    PermissionRequest) kind=approval; [ "$asks" ] && kind=question ;;
    PostToolBatch) kind=batch_done ;;
    Stop) kind=finished ;;
    StopFailure) kind=error ;;
    Interrupt) kind=stopped ;;
    SubagentStop) kind=helper_done ;;
    SessionEnd) kind=ended ;;
    *) return ;;
  esac
  [ "$kind" = tool ] && [ "$agent" ] && return
  if [ "$CLAUDE_PROJECT_DIR" ]; then
    path=$(printf '%s' "$CLAUDE_PROJECT_DIR" | LC_ALL=C tr -d '\000-\037' | LC_ALL=C sed 's/\\/\\\\/g; s/"/\\"/g')
  else path=$cwd; fi
  path=${path%%/.claude/worktrees/*}
  path=${path%/}
  if [ "$path" = "${HOME%/}" ]; then project=Home; else project=${path##*/}; fi
  body="{\"event\":\"$kind\",\"at\":$at,\"session\":\"$session\",\"turn\":\"$turn\",\"project\":\"$project\""
  [ "$agent" ] && body="$body,\"agent\":\"$agent\""
  if [ "$tool" ] && [ ! "$asks" ]; then
    case $tool in
      Bash|PowerShell) activity=command ;;
      Read|Grep|Glob) activity=read ;;
      Edit|Write|NotebookEdit) activity=edit ;;
      WebFetch|WebSearch) activity=web ;;
      Agent|Task) activity=helper ;;
      *) activity=other ;;
    esac
    body="$body,\"activity\":\"$activity\""
  fi
  if [ "$kind" = error ]; then
    case $error in ''|*[!a-z_]*) error=unknown ;; esac
    body="$body,\"error\":\"$error\""
  fi
  [ "$tasks" != 0 ] && body="$body,\"tasks\":$tasks"
  body="$body}"
  for file; do deliver "$file" & done
  wait
}
deliver() {
  # While a clock is off, don't keep trying it for small steps
  case $kind in tool|batch_done) [ -f "$1.off" ] && [ "$(find "$1.off" -mmin -1 2>/dev/null)" ] && return ;; esac
  read_clock "$1"
  case $kind in stopped|ended) quick=1 ;; *) quick= ;; esac  # Claude Code waits for these two events, so don't search then
  send "$address" /api/v1/event "$body" ${quick:-2}
  if [ "$status" = 000 ] && [ ! "$quick" ]; then
    # Its address may have changed, so look for it by name
    send "$host" /api/v1/event "$body" 4
    if [ "$status" != 000 ]; then
      new=$(printf 'header = "Authorization: Bearer %s"\n' "$key" | curl -sS --noproxy '*' -m 4 -K - -d '{}' -o /dev/null -w '%{remote_ip}' "http://$host/api/v1/nothing" 2>/dev/null)
      case $host in *:*) port=:${host##*:} ;; *) port= ;; esac
      [ -f "$1" ] || return  # disconnected in the meantime
      case $new in *.*.*.*) printf 'id=%s\naddress=%s\nhost=%s\nkey=%s\n' "$id" "$new$port" "$host" "$key" > "$1.new" && mv "$1.new" "$1" ;; esac
    fi
  fi
  case $status in
    000) : > "$1.off" ;;
    401) grep -q "^key=$key\$" "$1" && rm -f "${1:?}" "${1:?}.off" ;;  # disconnected on the clock's page, and not connected again since
    *) [ -f "$1.off" ] && rm -f "$1.off" ;;
  esac
  return 0
}

# --- Disconnecting

# Asks the screen to forget this computer. Done once it answers: 200, or 401 if it already had, as when its first answer was lost
ask_to_disconnect() {  # $2: how many seconds to wait
  read_clock "$1"
  send "$address" /api/v1/disconnect '{}' "$2"
  case $status in 200|401) ;; *) send "$host" /api/v1/disconnect '{}' 4 ;; esac  # by name if its address has changed
  case $status in 200|401) rm -f "${1:?}" "${1:?}.off" ;; esac
}
nobody_left() {
  for file in "$clocks"/*.txt "$clocks"/*.disconnecting; do [ -f "$file" ] && return 1; done
  return 0
}
lock() {  # one at a time, waiting $1 seconds. Several events can run at once
  tries=0
  until mkdir "$folder/busy" 2>/dev/null; do
    [ "$(find "$folder/busy" -prune -mmin +1 2>/dev/null)" ] && rmdir "$folder/busy" 2>/dev/null && continue  # left by one that was stopped
    [ $tries -ge "$1" ] && return 1
    tries=$((tries + 1)); sleep 1
  done
}
clean_up() {  # with no screen left to talk to, takes itself out of Claude Code and goes
  lock "$1" || return 1
  (
    nobody_left || exit 0  # connected again in the meantime
    prepare_settings ""
    save_settings || fail "Couldn't change $settings"
    # A screen that never answered may still list this computer. With the same number, connecting again would replace that entry
    [ "$gave_up" ] || rm -f "${folder:?}/machine.txt"
    rm -f "${clocks:?}"/*.off
    rmdir "$clocks" 2>/dev/null
    rm -f "${folder:?}/deskglance.sh"
  )
  result=$?
  rmdir "$folder/busy"
  return $result
}

# --- Changing Claude Code's settings. Works on the text, so everything else in the file stays exactly as it was.

edit_settings() {  # the new text for the settings. An empty hook removes ours
  { [ -f "$settings" ] && cat "$settings"; echo; } | LC_ALL=C hook=$1 awk '
    function trim(s) { gsub(/^[ \t\r\n]+|[ \t\r\n]+$/, "", s); return s }
    function parts(raw, out,   i, c, depth, quoted, n, len, from, last) {  # members of an object, or items of a list
      split("", out); len = length(raw); from = 2; depth = quoted = n = 0
      for (i = 2; i < len; i++) {
        c = substr(raw, i, 1)
        if (quoted) { if (c == "\\") i++; else if (c == "\"") quoted = 0 }
        else if (c == "\"") quoted = 1
        else if (c == "{" || c == "[") depth++
        else if (c == "}" || c == "]") { if (--depth < 0) bad = 1 }
        else if (c == "," && depth == 0) { out[++n] = trim(substr(raw, from, i - from)); if (out[n] == "") bad = 1; from = i + 1 }
      }
      last = trim(substr(raw, from, len - from))
      if (last != "") out[++n] = last; else if (n) bad = 1
      if (quoted || depth) bad = 1
      return n
    }
    function key(m) { if (!match(m, /^"([^"\\]|\\.)*"[ \t\r\n]*:/)) { bad = 1; return "" } match(m, /^"([^"\\]|\\.)*"/); return substr(m, 2, RLENGTH - 2) }
    function val(m) { sub(/^"([^"\\]|\\.)*"[ \t\r\n]*:/, "", m); return trim(m) }
    function wrapped(s, a, b) { if (substr(s, 1, 1) != a || substr(s, length(s), 1) != b) bad = 1 }
    # Everything runs in the background, except the end of a session: Claude Code stops background work as it closes
    function ours_for(name,   t) { t = hook; if (name == "SessionEnd") sub(/"async": true, /, "", t); return t }
    function put(name, items) { made[++m] = "\"" name "\": [\n      " items "\n    ]" }
    { all = all $0 "\n" }
    END {
      hook = ENVIRON["hook"]
      if (substr(all, 1, 3) == "\357\273\277") all = substr(all, 4)
      all = trim(all); if (all == "") all = "{}"
      wrapped(all, "{", "}")
      count = parts(all, top); at = 0; hooks = "{}"
      for (i = 1; i <= count; i++) if (key(top[i]) == "hooks") { at = i; hooks = val(top[i]) }
      wrapped(hooks, "{", "}")
      total = split("UserPromptSubmit PreToolUse PostToolBatch PermissionRequest Stop StopFailure Interrupt SubagentStop SessionEnd", names, " ")
      if (hook != "") for (i = 1; i <= total; i++) todo[names[i]] = 1
      h = parts(hooks, had)
      for (i = 1; i <= h; i++) {
        name = key(had[i]); list = val(had[i]); wrapped(list, "[", "]")
        n = parts(list, item); kept = ""; ours = 0
        for (j = 1; j <= n; j++) {
          copy = item[j]
          if (item[j] ~ /\/deskglance\/deskglance\./ && gsub(/"command"[ \t\r\n]*:/, "", copy) == 1) { ours = 1; continue }
          kept = kept (kept == "" ? "" : ",\n      ") item[j]
        }
        if (name in todo) { delete todo[name]; ours = 1; kept = kept (kept == "" ? "" : ",\n      ") ours_for(name) }
        if (!ours) made[++m] = had[i]; else if (kept != "") put(name, kept)
      }
      for (i = 1; i <= total; i++) if (names[i] in todo) put(names[i], ours_for(names[i]))
      if (bad) exit 1
      text = "\"hooks\": {\n    "
      for (i = 1; i <= m; i++) text = text (i > 1 ? ",\n    " : "") made[i]
      text = text "\n  }"
      if (!at && m) at = ++count
      out = ""
      for (i = 1; i <= count; i++) { if (i == at && !m) continue; out = out (out == "" ? "" : ",\n  ") (i == at ? text : top[i]) }
      printf "{\n  %s\n}\n", out
    }'
}
prepare_settings() {
  edit_settings "$1" > "$folder/settings-new.json" && return
  rm -f "$folder/settings-new.json"
  fail "Claude Code's settings file isn't valid, so nothing was changed. Fix it first: $settings"
}
save_settings() {  # written in place, so a linked file stays linked
  if [ -f "$settings" ]; then cmp -s "$settings" "$folder/settings-new.json" || cp "$settings" "$folder/settings-before.json"; fi
  cat "$folder/settings-new.json" > "$settings" && rm -f "$folder/settings-new.json"
}
fail() { echo "Not done: $1"; exit 1; }

connect() {
  lock 5 || fail "Another change is still going on. Try again in a minute."
  trap 'rmdir "$folder/busy" 2>/dev/null' EXIT
  [ -f "$folder/deskglance.sh" ] || fail "An earlier disconnect was just finishing. Paste the line again."
  address=$1 id=$2 key=none
  script=$(printf '%s' "$folder/deskglance.sh" | sed 's/\\/\\\\/g; s/"/\\"/g')
  prepare_settings "{ \"hooks\": [{ \"type\": \"command\", \"command\": \"sh \\\"$script\\\"\", \"async\": true, \"timeout\": 10 }] }"  # check before using up the code
  [ -s "$folder/machine.txt" ] || od -An -N16 -tx1 /dev/urandom | tr -d ' \n' > "$folder/machine.txt"
  computer=$(hostname 2>/dev/null | sed 's/\..*//; s/[\\"]//g')
  send "$address" /api/v1/pair "{\"code\":\"$3\",\"computer\":\"$computer\",\"machine\":\"$(cat "$folder/machine.txt")\"}" 8
  [ "$status" = 000 ] && fail "Couldn't reach the screen at $address. Is this computer on the same network?"
  [ "$status" = 200 ] || fail "$(field message)"
  name=$(field name) host=$(field host) key=$(field key)
  mkdir -p "$clocks"
  printf 'id=%s\naddress=%s\nhost=%s\nkey=%s\n' "$id" "$address" "$host" "$key" > "$clocks/$id.txt"
  rm -f "${clocks:?}/$id.disconnecting" "${clocks:?}/$id.disconnecting.off"
  save_settings || fail "Couldn't change $settings"
  send "$address" /api/v1/event '{"event":"test"}' 8
  echo "Connected to $name. It should say so now."
  echo "Claude Code sessions that are already open may need restarting."
  echo "To undo: sh \"$folder/deskglance.sh\" disconnect"
}
disconnect() {
  prepare_settings ""; rm -f "${folder:?}/settings-new.json"  # find out now if they can't be changed
  gave_up=
  # From here on nothing about Claude Code is sent, though sessions still open keep running this script
  for file in "$clocks"/*.txt; do
    [ -f "$file" ] || continue
    rm -f "${file:?}.off"
    mv -f "$file" "${file%.txt}.disconnecting" && touch "${file%.txt}.disconnecting"  # its age says when to give up
  done
  for file in "$clocks"/*.disconnecting; do [ -f "$file" ] && ask_to_disconnect "$file" 3 & done
  wait
  if ! nobody_left && [ "$action" = remove ]; then gave_up=1; rm -f "${clocks:?}"/*.disconnecting; fi
  if ! nobody_left; then
    echo "Disconnecting. Claude Code no longer sends anything, but the screen can't be reached, so it may still list this computer."
    echo "It will be told by itself, within about an hour of using Claude Code with the screen on. This script then removes itself."
    echo "To remove it now instead: sh \"$folder/deskglance.sh\" remove"
    return
  fi
  clean_up 5 || fail "Something else is changing the settings. Try again in a minute."
  if [ "$gave_up" ]; then echo "Removed, but the screen doesn't know. Press Disconnect on its page if it still lists this computer."
  else echo "Disconnected. The screen has confirmed it, and Claude Code no longer sends anything to it."; fi
}

case $action in
  event) send_event > /dev/null 2>&1; exit 0 ;;  # never bother Claude Code with our problems
  connect) connect "$2" "$3" "$4" ;;
  disconnect|remove) disconnect ;;
  *) fail "Unknown: $action" ;;
esac
