# DeskGlance helper: tells your DeskGlance what Claude Code is doing.
# Claude Code runs this in the background for each event. It sends only the project's name, the state
# and the kind of activity. Prompts, replies, commands, file names and paths never leave this computer.
#   deskglance.ps1 disconnect    stop sending, and remove this from Claude Code
param([string]$Action = 'event', [string]$Address, [string]$Clock, [string]$Code)
$ErrorActionPreference = 'Stop'
$Folder = Split-Path -Parent $MyInvocation.MyCommand.Path
$Clocks = Join-Path $Folder 'clocks'
$Settings = Join-Path (Split-Path -Parent $Folder) 'settings.json'
$Utf8 = New-Object Text.UTF8Encoding $false
$Events = 'UserPromptSubmit', 'PreToolUse', 'PostToolBatch', 'PermissionRequest', 'Stop', 'StopFailure', 'Interrupt', 'SubagentStop', 'SessionEnd'

function Read-Clocks([string]$kind = '*.txt') {
  if (-not (Test-Path $Clocks)) { return }
  foreach ($file in [IO.Directory]::GetFiles($Clocks, $kind)) {
    $c = @{ file = $file }
    foreach ($line in [IO.File]::ReadAllLines($file)) { $k, $v = $line -split '=', 2; $c[$k] = $v }
    $c
  }
}
function Save-Clock($c) {
  $lines = foreach ($k in 'id', 'address', 'host', 'key') { "$k=$($c[$k])" }
  [IO.File]::WriteAllText($c.file, ($lines -join "`n") + "`n", $Utf8)
}
function Get-Json { Add-Type -AssemblyName System.Web.Extensions; $j = New-Object Web.Script.Serialization.JavaScriptSerializer; $j.MaxJsonLength = [int]::MaxValue; $j.RecursionLimit = 1000; $j }

# Sends one message to several clocks at once. Returns the reply for each; status 0 means none came.
# Plain connections, because Windows' own web client takes 0.4 s longer to get going.
function Send-All($list, [string]$field, [string]$path, [string]$body, [int]$wait) {
  $clock = [Diagnostics.Stopwatch]::StartNew()
  $content = $Utf8.GetBytes($body)
  $sent = foreach ($c in $list) {
    $where, $port = $c[$field] -split ':', 2
    $tcp = New-Object Net.Sockets.TcpClient ([Net.Sockets.AddressFamily]::InterNetwork)
    @{ clock = $c; tcp = $tcp; status = 0; body = ''; task = $tcp.ConnectAsync($where, [int]$(if ($port) { $port } else { 80 })) }
  }
  foreach ($r in $sent) {
    try {
      if (-not $r.task.Wait([Math]::Max(1, $wait - $clock.ElapsedMilliseconds))) { continue }
      $head = "POST $path HTTP/1.0`r`nHost: $($r.clock[$field])`r`nContent-Type: application/json`r`nContent-Length: $($content.Length)`r`n"
      if ($r.clock.key) { $head += "Authorization: Bearer $($r.clock.key)`r`n" }
      $bytes = $Utf8.GetBytes("$head`r`n") + $content
      $r.stream = $r.tcp.GetStream()
      $r.stream.Write($bytes, 0, $bytes.Length)
    } catch {}
  }
  foreach ($r in $sent) {
    if ($r.stream) {
      try {
        $r.stream.ReadTimeout = [Math]::Max(200, $wait - $clock.ElapsedMilliseconds)
        $got = New-Object IO.MemoryStream; $part = New-Object byte[] 4096
        while (($n = $r.stream.Read($part, 0, 4096)) -gt 0) {  # the screen may never hang up, so stop at the length it gives
          $got.Write($part, 0, $n)
          $raw = [Text.Encoding]::GetEncoding(28591).GetString($got.ToArray())  # one letter for each byte
          if ($raw -match '(?s)^.*?\r\nContent-Length: (\d+)\r\n.*?\r\n\r\n(.*)$' -and $Matches[2].Length -ge [int]$Matches[1]) { break }
        }
        $text = $Utf8.GetString($got.ToArray())
        if ($text -match '(?s)^HTTP/1\.\d (\d{3}).*?\r\n\r\n(.*)$') { $r.status = [int]$Matches[1]; $r.body = $Matches[2] }
        if ($r.clock.id -and $r.body -notlike "*`"clock`":`"$($r.clock.id)`"*") { $r.status = 0 }  # something else has that address now
      } catch {}
    }
    $r.tcp.Close()
    $r
  }
}

function Send-Event {
  # The time this program was started is closer to when the event happened than the time now
  $at = [DateTimeOffset]::new([Diagnostics.Process]::GetCurrentProcess().StartTime).ToUnixTimeMilliseconds()
  $list = @(Read-Clocks)
  if (-not $list) { return }
  $text = (New-Object IO.StreamReader ([Console]::OpenStandardInput()), $Utf8).ReadToEnd()
  $json = Get-Json
  $e = $json.DeserializeObject($text)
  $tool = [string]$e['tool_name']
  $asks = $tool -in 'AskUserQuestion', 'ExitPlanMode'
  $kind = switch ([string]$e['hook_event_name']) {
    'UserPromptSubmit' { 'prompt' }
    'PreToolUse' { if ($asks) { 'question' } else { 'tool' } }
    'PermissionRequest' { if ($asks) { 'question' } else { 'approval' } }
    'PostToolBatch' { 'batch_done' }
    'Stop' { 'finished' }
    'StopFailure' { 'error' }
    'Interrupt' { 'stopped' }
    'SubagentStop' { 'helper_done' }
    'SessionEnd' { 'ended' }
  }
  $agent = [string]$e['agent_id']
  if (-not $kind -or ($kind -eq 'tool' -and $agent)) { return }

  $m = @{ event = $kind; at = $at; session = [string]$e['session_id']; turn = [string]$e['prompt_id'] }
  if ($agent) { $m.agent = $agent }
  $path = ([string]$(if ($env:CLAUDE_PROJECT_DIR) { $env:CLAUDE_PROJECT_DIR } else { $e['cwd'] }) -replace '\\', '/').TrimEnd('/')
  $path = $path -replace '/\.claude/worktrees/.*$', ''
  $m.project = if ($path -eq ($HOME -replace '\\', '/').TrimEnd('/')) { 'Home' } else { ($path -split '/')[-1] }
  if ($tool -and -not $asks) {
    $m.activity = switch -Regex ($tool) {
      '^(Bash|PowerShell)$' { 'command'; break }
      '^(Read|Grep|Glob)$' { 'read'; break }
      '^(Edit|Write|NotebookEdit)$' { 'edit'; break }
      '^(WebFetch|WebSearch)$' { 'web'; break }
      '^(Agent|Task)$' { 'helper'; break }
      default { 'other' }
    }
  }
  if ($kind -eq 'error') { $m.error = if ([string]$e['error'] -match '^[a-z_]{1,24}$') { $e['error'] } else { 'unknown' } }
  if ($e['background_tasks']) { $m.tasks = @($e['background_tasks']).Count }

  # While a clock is off, don't keep trying it for small steps
  if ($kind -in 'tool', 'batch_done') {
    $list = @($list | Where-Object { $off = "$($_.file).off"; -not ((Test-Path $off) -and ([DateTime]::UtcNow - [IO.File]::GetLastWriteTimeUtc($off)).TotalSeconds -lt 20) })
    if (-not $list) { return }
  }
  $body = $json.Serialize($m)
  $lost = @()
  foreach ($r in @(Send-All $list 'address' '/api/v1/event' $body $(if ($kind -in 'stopped', 'ended') { 700 } else { 1500 }))) {
    if ($r.status) { Close-Send $r } else { $lost += $r.clock }
  }
  # Its address may have changed, so look for it by name. Claude Code waits for these two events, so not then.
  if ($lost -and $kind -notin 'stopped', 'ended') {
    foreach ($r in @(Send-All $lost 'host' '/api/v1/event' $body 3000)) {
      if ($r.status) {
        try { $r.clock.address = [string]([Net.Dns]::GetHostAddresses(($r.clock.host -split ':')[0]) | Where-Object AddressFamily -eq InterNetwork | Select-Object -First 1) + $(if ($r.clock.host -match ':\d+$') { $Matches[0] }); Save-Clock $r.clock } catch {}
        Close-Send $r
      } else { [IO.File]::WriteAllText("$($r.clock.file).off", '') }
    }
  }
}
function Close-Send($r) {
  if ($r.status -eq 401) { Remove-Item $r.clock.file }  # disconnected on the clock's page
  if (Test-Path "$($r.clock.file).off") { Remove-Item "$($r.clock.file).off" }
}

# --- Changing Claude Code's settings. Works on the text, so everything else in the file stays exactly as it was.

function Split-Parts([string]$raw) {  # the members of an object, or the items of a list
  $depth = 0; $start = 1; $quoted = $false
  $out = New-Object Collections.Generic.List[string]
  for ($i = 1; $i -lt $raw.Length - 1; $i++) {
    $c = $raw[$i]
    if ($quoted) { if ($c -eq '\') { $i++ } elseif ($c -eq '"') { $quoted = $false } }
    elseif ($c -eq '"') { $quoted = $true }
    elseif ($c -eq '{' -or $c -eq '[') { $depth++ }
    elseif ($c -eq '}' -or $c -eq ']') { $depth-- }
    elseif ($c -eq ',' -and $depth -eq 0) { $out.Add($raw.Substring($start, $i - $start).Trim()); $start = $i + 1 }
  }
  $last = $raw.Substring($start, $raw.Length - 1 - $start).Trim()
  if ($last) { $out.Add($last) }
  , $out
}
function Split-Member([string]$m) { if ($m -match '(?s)^"((?:[^"\\]|\\.)*)"\s*:\s*(.*)$') { $Matches[1], $Matches[2] } else { throw 'unreadable' } }

# Everything runs in the background, except the goodbye: Claude Code stops background work as it closes.
function Get-Hook([string]$name, [string]$hook) { if ($name -eq 'SessionEnd') { $hook.Replace('"async": true, ', '') } else { $hook } }

function Edit-Settings([string]$raw, [string]$hook) {  # an empty $hook removes ours
  $raw = $raw.Trim([char]0xFEFF).Trim()
  if (-not $raw) { $raw = '{}' }
  if ((Get-Json).DeserializeObject($raw) -isnot [Collections.IDictionary]) { throw 'unreadable' }
  $members = Split-Parts $raw
  $at = -1; $hooks = '{}'
  for ($i = 0; $i -lt $members.Count; $i++) { $k, $v = Split-Member $members[$i]; if ($k -eq 'hooks') { $at = $i; $hooks = $v } }
  if ($hooks[0] -ne '{') { throw 'unreadable' }
  $todo = New-Object Collections.Generic.List[string]
  if ($hook) { $todo.AddRange([string[]]$Events) }
  $new = New-Object Collections.Generic.List[string]
  $write = { param($name, $items) $new.Add("`"$name`": [`n      " + ($items -join ",`n      ") + "`n    ]") }
  foreach ($member in (Split-Parts $hooks)) {
    $name, $list = Split-Member $member
    if ($list[0] -ne '[') { throw 'unreadable' }
    $had = Split-Parts $list
    $items = @($had | Where-Object { -not ($_ -like '*/deskglance/deskglance.*' -and ([regex]::Matches($_, '"command"\s*:')).Count -eq 1) })
    $ours = $items.Count -ne $had.Count
    if ($todo.Contains($name)) { [void]$todo.Remove($name); $items += Get-Hook $name $hook; $ours = $true }
    if (-not $ours) { $new.Add($member) } elseif ($items.Count) { & $write $name $items }
  }
  foreach ($name in $todo) { & $write $name @(Get-Hook $name $hook) }
  $text = "`"hooks`": {`n    " + ($new -join ",`n    ") + "`n  }"
  if ($at -ge 0) { if ($new.Count) { $members[$at] = $text } else { $members.RemoveAt($at) } } elseif ($new.Count) { $members.Add($text) }
  $all = "{`n  " + ($members -join ",`n  ") + "`n}`n"
  [void](Get-Json).DeserializeObject($all)
  $all
}
function Update-Settings([string]$hook) {
  $raw = if (Test-Path $Settings) { [IO.File]::ReadAllText($Settings) } else { '' }
  try { $new = Edit-Settings $raw $hook } catch { throw "Claude Code's settings file isn't valid, so nothing was changed. Fix it first: $Settings" }
  if ($new -eq $raw) { return { } }
  { if ($raw) { [IO.File]::WriteAllText((Join-Path $Folder 'settings-before.json'), $raw, $Utf8) }; [IO.File]::WriteAllText($Settings, $new, $Utf8) }.GetNewClosure()
}

function Connect-Clock {
  $script = ($MyInvocation.ScriptName -replace '\\', '/')
  $command = "powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \`"$script\`""
  $save = Update-Settings "{ `"hooks`": [{ `"type`": `"command`", `"command`": `"$command`", `"async`": true, `"timeout`": 10 }] }"  # check before using up the code
  $idFile = Join-Path $Folder 'machine.txt'
  if (-not (Test-Path $idFile)) { [IO.File]::WriteAllText($idFile, [Guid]::NewGuid().ToString('N')) }
  $json = Get-Json
  $body = $json.Serialize(@{ code = $Code; computer = $env:COMPUTERNAME; machine = [IO.File]::ReadAllText($idFile) })
  $c = @{ id = $Clock; address = $Address }
  $r = Send-All @($c) 'address' '/api/v1/pair' $body 8000
  if (-not $r.status) { throw "Couldn't reach the screen at $Address. Is this computer on the same network?" }
  $answer = $json.DeserializeObject($r.body)
  if ($r.status -ne 200) { throw $answer['message'] }
  [void](New-Item -ItemType Directory -Force $Clocks)
  $c.file = Join-Path $Clocks "$Clock.txt"; $c.host = $answer['host']; $c.key = $answer['key']
  Save-Clock $c
  Remove-Item ([IO.Path]::ChangeExtension($c.file, '.bye')) -ErrorAction SilentlyContinue
  & $save
  [void](Send-All @($c) 'address' '/api/v1/event' '{"event":"test"}' 8000)
  Write-Host "Connected to $($answer['name']). It should say so now."
  Write-Host 'Claude Code sessions that are already open may need restarting.'
  Write-Host "To undo: powershell -ExecutionPolicy Bypass -File `"$($MyInvocation.ScriptName)`" disconnect"
}
function Disconnect-Clocks {
  $save = Update-Settings ''
  & $save
  # Sessions still open keep running this script. It only sends to .txt files, so from here on they send nothing
  foreach ($c in @(Read-Clocks)) { Move-Item -Force $c.file ([IO.Path]::ChangeExtension($c.file, '.bye')) }
  $left = @(Read-Clocks '*.bye')
  foreach ($field in 'address', 'host') {  # by name if its address has changed
    if (-not $left) { break }
    $left = @(foreach ($r in @(Send-All $left $field '/api/v1/disconnect' '{}' 3000)) {
      if ($r.status -in 200, 401) { Remove-Item $r.clock.file } else { $r.clock }  # 401: it had already forgotten this computer
    })
  }
  if ($left) {  # what's needed to try again stays
    Write-Host "Claude Code no longer sends anything, but the screen didn't confirm it, so it may still list this computer."
    Write-Host "Run this again when the screen is on and on this network, or press Disconnect on the screen's page."
    exit 1
  }
  Remove-Item -Recurse -Force $Clocks -ErrorAction SilentlyContinue
  Remove-Item -Force (Join-Path $Folder 'deskglance.ps1'), (Join-Path $Folder 'machine.txt') -ErrorAction SilentlyContinue
  Write-Host 'Disconnected. Claude Code no longer sends anything to your screen.'
}

if ($Action -eq 'event') { try { Send-Event } catch {}; exit 0 }  # never bother Claude Code with our problems
try { if ($Action -eq 'connect') { Connect-Clock } elseif ($Action -eq 'disconnect') { Disconnect-Clocks } else { throw "Unknown: $Action" } }
catch { Write-Host "Not done: $($_.Exception.Message)"; exit 1 }
