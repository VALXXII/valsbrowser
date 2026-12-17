param([switch]$SkipCard, [switch]$SkipForms, [ValidateSet('', 'listener', 'host', 'seed')][string]$Build = '', [switch]$Prebuilt)
# Screen-reader QA (real windows: run it on the test server under the screen lock, never on a person's desktop). A UI
# Automation client (tests/accessibility/uia_listen.cpp) hears what Narrator would hear, without speaking: every
# notification, live region, system alert and focus change on the desktop, and the UI Automation tree of our popups.
#   A. The update card: tests/update-integration/e2e_install.py (production src/main.cpp, the real card, the MOCK
#      transport serving a local folder: the real update server is never contacted). Each state is said once; the
#      cross is in the tree (« Masquer » / "Hide", its tip as help) while « En cours » and « Prête » show.
#   B. The list under an e-mail field and a refused form, on the product code with only the test fixture pin
#      (tests/e2e/mtls_host.cpp: the vault forced INACTIVE, nothing of the vault is used), a synthetic profile under
#      build\ with two fictitious typed e-mails (no account), the local HTTPS fixture tests/e2e/autofill_server.py on
#      127.0.0.1. The list's arrival and the chosen row are said; a refused form's reason is heard ONCE (our bubble),
#      never a second time from the page (notification, live region, alert, or the focused field's description).
# Agent guard: the host starts through Use-AgentGuardBrowser (BROWSER_ANNOTATIONS_TEST=1, empty agent folders).
# Evidence: build\screen-reader\ (the listener logs, the host log excerpt, captures of the list and the bubble).
# Compiling apart (a shared machine that hands out one compile place at a time): -Build listener|host|seed compiles that
# one program and stops; -Prebuilt then runs without compiling (part A uses e2e_install.py --prebuilt: run
# tests/update-integration/run_all.py, or e2e_install.py once, before it).
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
. (Join-Path $PSScriptRoot 'job_guard.ps1')   # every process started here dies with this script, even interrupted
. (Join-Path $PSScriptRoot '..\agent-guard\agent-guard.ps1')   # no key in this run, no agent for the host: tests/agent-guard
$root = (Resolve-Path '.').Path; $work = Join-Path $root 'build\screen-reader'; $evidence = Join-Path $work 'evidence'
$script:fails = 0
function Check([bool]$ok, [string]$what) { if ($ok) { "ok   $what" } else { "FAIL $what"; $script:fails++ } }
$gxx = Join-Path $root 'tools\w64devkit\bin\g++.exe'
$port = 18453; $cdp = 9407; $origin = "https://127.0.0.1:$port"
Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @"
using System; using System.Runtime.InteropServices; using System.Text; using System.Drawing; using System.Drawing.Imaging;
public static class SR {
  [DllImport("user32.dll")] static extern IntPtr SetProcessDpiAwarenessContext(IntPtr v);
  [DllImport("user32.dll")] static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
  [DllImport("user32.dll")] static extern bool SystemParametersInfo(uint a, uint b, ref bool v, uint c);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  public static void Aware() { try { SetProcessDpiAwarenessContext((IntPtr)(-4)); } catch { } }
  public static bool Animations() { bool v = false; SystemParametersInfo(0x1042, 0, ref v, 0); return v; }
  public static uint PidOf(IntPtr h) { uint p; GetWindowThreadProcessId(h, out p); return p; }
  public static bool Front(IntPtr h, uint pid) {
    for (int i = 0; i < 5; i++) {
      ShowWindow(h, 9); keybd_event(0x12, 0, 0, UIntPtr.Zero); keybd_event(0x12, 0, 2, UIntPtr.Zero); SetForegroundWindow(h);
      System.Threading.Thread.Sleep(250); if (PidOf(GetForegroundWindow()) == pid) return true; }
    return false; }
  public static IntPtr Find(string cls, uint pid) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((h, l) => { var s = new StringBuilder(128); GetClassName(h, s, 128); if (s.ToString() == cls && PidOf(h) == pid && IsWindowVisible(h)) { found = h; return false; } return true; }, IntPtr.Zero);
    return found; }
  public static void Capture(IntPtr h, string path) {
    RECT r; GetWindowRect(h, out r);
    using (var b = new Bitmap(r.R - r.L, r.B - r.T, PixelFormat.Format32bppArgb)) { using (var g = Graphics.FromImage(b)) g.CopyFromScreen(r.L, r.T, 0, 0, b.Size); b.Save(path, ImageFormat.Png); } }
}
"@
[SR]::Aware()
"     window animations (SPI_GETCLIENTAREAANIMATION): $([SR]::Animations())"
New-Item -ItemType Directory -Force $work, $evidence | Out-Null

# ---- the three programs ------------------------------------------------------------------------------------------------
$bin = Join-Path $work 'bin'; New-Item -ItemType Directory -Force $bin | Out-Null
$listener = Join-Path $bin 'uia_listen.exe'; $hostBuilt = Join-Path $bin 'browser.exe'; $seed = Join-Path $bin 'autofill_seed.exe'
$builds = [ordered]@{
  listener = { & $gxx -std=c++17 -O1 -Wall -Wextra -static -municode tests/accessibility/uia_listen.cpp -o $listener -lole32 -loleaut32 -luuid }
  host = { & $gxx -std=c++17 -O1 -w -static -municode -mwindows -DBROWSER_NO_ANNOTATIONS -DTVG_STATIC '-Ideps/thorvg-1.1.3/inc' -Isrc '-Ideps/webview2/build/native/include' tests/e2e/mtls_host.cpp src/native-lottie.cpp src/update-core.cpp src/update-package.cpp src/update-toast.cpp src/annotations.cpp src/agent-connect.cpp build/lottie-backend/src/libthorvg-1.a -o $hostBuilt -lole32 -luuid -lcomctl32 -lshlwapi -lgdi32 -ld2d1 -ldwrite -lwindowscodecs -ldwmapi -lwinhttp -lbcrypt -lshell32 -luser32 -lkernel32 -ladvapi32 -lcrypt32 -loleaut32 -luserenv }
  seed = { & $gxx -std=c++17 -O1 -static -municode -Isrc tests/e2e/autofill_seed.cpp -o $seed -lshell32 -lole32 -ladvapi32 }
}
if ($Build) { & $builds[$Build]; if ($LASTEXITCODE -ne 0) { "FAIL build $Build"; exit 1 }; "built $Build"; exit 0 }
foreach ($name in $builds.Keys) {
  $exe = @{ listener = $listener; host = $hostBuilt; seed = $seed }[$name]
  if ($Prebuilt) { if (!(Test-Path $exe)) { throw "-Prebuilt: $exe is missing (run with -Build $name first)" } }
  else { & $builds[$name]; if ($LASTEXITCODE -ne 0) { throw "$name build failed" } }
}
function Start-Listen([string]$name) {
  $log = Join-Path $evidence "uia-$name.log"; $stop = Join-Path $work "stop-$name"; Remove-Item $stop -ErrorAction SilentlyContinue
  $p = Start-Process -FilePath $listener -ArgumentList "`"$log`"", "`"$stop`"" -PassThru -WindowStyle Hidden
  for ($i = 0; $i -lt 50; $i++) { if ((Get-Content $log -Raw -ErrorAction SilentlyContinue) -match 'READY listening') { break }; Start-Sleep -Milliseconds 100 }
  return @{ Process = $p; Log = $log; Stop = $stop } }
function Stop-Listen($l) {
  Set-Content $l.Stop 'stop'; if (!$l.Process.WaitForExit(5000)) { Stop-Process -Id $l.Process.Id -Force }
  Remove-Item $l.Stop -ErrorAction SilentlyContinue
  return @(Get-Content $l.Log -Encoding UTF8) }
# Parsed lines: @{ ms; kind; pid; process; rest (tab separated fields after the process) }
function Events($lines, [string]$kind) {
  foreach ($line in $lines) { $f = $line -split "`t"; if ($f.Count -ge 4 -and $f[1] -eq $kind) { [pscustomobject]@{ ms = [int64]$f[0]; pid = $f[2]; process = $f[3]; fields = $f[4..($f.Count - 1)]; line = $line } } } }

# ---- A. the update card ------------------------------------------------------------------------------------------------
if (!$SkipCard) {
  "---- A. update card (production host, mock transport)"
  $l = Start-Listen 'card'
  # as run_all.py runs it (no -I: it imports compile_plan from its own folder); its stderr goes to the log, never stops this script
  $ErrorActionPreference = 'Continue'
  try { & python tests/update-integration/e2e_install.py @(if ($Prebuilt) { '--prebuilt' }) *> (Join-Path $evidence 'e2e_install.log'); $code = $LASTEXITCODE } finally { $lines = Stop-Listen $l; $ErrorActionPreference = 'Stop' }
  Check ($code -eq 0) "e2e_install.py (mock transport) passed (exit $code; evidence\e2e_install.log)"
  Check (@($lines | Where-Object { $_ -match "`tREADY notifications" }).Count -eq 1) 'the listener hears notifications (IUIAutomation5)'
  # the card's own announcements (its activity id): e2e_install.py runs the host as browser.exe or under other names
  $notes = @(Events $lines 'NOTE' | Where-Object { $_.fields[2] -in 'UpdateCardStatus', 'UpdateCardAlert' })
  "     the card's announcements: $($notes.Count)"; foreach ($n in $notes) { "       $($n.ms) ms  $($n.process)  $($n.fields[-1])" }
  Check (@($notes | Where-Object { $_.fields[-1] -match '^(Mise \S+ jour disponible|New update available|Update available)' }).Count -gt 0 -and @($notes | Where-Object { $_.fields[-1] -match '^(T\S+l\S+chargement en cours|Downloading)' }).Count -gt 0) 'the card is heard: « Mise à jour disponible », then « Téléchargement en cours »'
  # Each state once: no text said twice in a row within 1 s (a repeat after a new state is a new announcement).
  $twice = 0; for ($i = 1; $i -lt $notes.Count; $i++) { if ($notes[$i].fields[-1] -eq $notes[$i - 1].fields[-1] -and $notes[$i].pid -eq $notes[$i - 1].pid -and $notes[$i].ms - $notes[$i - 1].ms -lt 1000) { $twice++ } }
  Check ($twice -eq 0) 'no state is said twice in a row'
  $cross = @($lines | Where-Object { $_ -match "^(\d+`t)?TREE`tBrowserUpdateToast`t\d`tButton`t(Masquer|Hide) \| .+ \| UpdateCardHide \| focusable$" })
  "     tree lines of the cross: $($cross.Count)"; $cross | Select-Object -First 2 | ForEach-Object { "       $_" }
  Check ($cross.Count -gt 0) 'the cross is in the card''s tree: a button « Masquer » / "Hide", its tip as help, focusable'
  $order = @($lines | Where-Object { $_ -match "TREE`tBrowserUpdateToast`t" } | Select-Object -First 5)
  "     first card tree seen:"; $order | ForEach-Object { "       $_" }
}

# ---- B. the list under an e-mail field, a refused form -----------------------------------------------------------------
if (!$SkipForms) {
  "---- B. list under an e-mail field, refused form (product code + fixture pin, vault inactive)"
  $hostDir = Join-Path $work 'host'; $hostExe = Join-Path $hostDir 'browser.exe'; $hostLog = Join-Path $hostDir 'prototype.log'; $pki = Join-Path $work 'pki'
  function HostPids { Get-CimInstance Win32_Process -Filter "Name='browser.exe'" | Where-Object { $_.ExecutablePath -ieq $hostExe } | ForEach-Object ProcessId }
  foreach ($p in HostPids) { Stop-Process -Id $p -Force }
  Remove-Item $hostDir, $pki -Recurse -Force -ErrorAction SilentlyContinue; New-Item -ItemType Directory -Force $hostDir, $pki | Out-Null
  Copy-Item $hostBuilt $hostExe
  Copy-Item (Join-Path $root 'deps\webview2\build\native\x64\WebView2Loader.dll') $hostDir; Copy-Item (Join-Path $root 'assets') "$hostDir\assets" -Recurse
  [IO.File]::WriteAllText((Join-Path $hostDir 'profiles.txt'), "browser-profiles 1`nlast=default`np=default|house|0|0|1|Personnel`n")
  & $seed $hostDir $origin '-' '-' 'valentin.m@example.com' 'valerie.d@example.org'   # « - »: no account, nothing in the vault
  Check ($LASTEXITCODE -eq 0) 'synthetic profile: two fictitious typed e-mails, no account'
  $o = 'C:\Program Files\Git\usr\bin\openssl.exe'; $ErrorActionPreference = 'Continue'
  & $o req -x509 -newkey rsa:2048 -nodes -keyout "$pki\server.key" -out "$pki\server.crt" -days 1 -subj '/CN=127.0.0.1' -addext 'subjectAltName=IP:127.0.0.1' 2>&1 | Out-Null
  & $o x509 -in "$pki\server.crt" -outform DER -out "$pki\server.der" 2>&1 | Out-Null
  $ErrorActionPreference = 'Stop'
  [IO.File]::WriteAllText("$pki\pin.txt", "host=127.0.0.1`nport=$port`nsha256=$((Get-FileHash "$pki\server.der" -Algorithm SHA256).Hash.ToLower())`n")
  $server = Start-Process python -ArgumentList '-I', 'tests/e2e/autofill_server.py', $pki, "$port" -PassThru -WindowStyle Hidden
  $env:BROWSER_E2E_PIN_MANIFEST = "$pki\pin.txt"; $env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS = "--remote-debugging-port=$cdp"
  $script:cid = 0
  function Page { for ($i = 0; $i -lt 60; $i++) { try { $t = (Invoke-RestMethod "http://127.0.0.1:$cdp/json") | ForEach-Object { $_ } | Where-Object { $_.type -eq 'page' } | Select-Object -Last 1; if ($t) { break } } catch {}; Start-Sleep -Milliseconds 300 }
    $ws = New-Object System.Net.WebSockets.ClientWebSocket; $ws.ConnectAsync([Uri]$t.webSocketDebuggerUrl, [Threading.CancellationToken]::None).Wait(); return $ws }
  function Send($ws, [string]$method, $params) {
    $script:cid++; $b = [Text.Encoding]::UTF8.GetBytes((@{ id = $script:cid; method = $method; params = $params } | ConvertTo-Json -Depth 6 -Compress))
    $ws.SendAsync([ArraySegment[byte]]::new($b), 'Text', $true, [Threading.CancellationToken]::None).Wait()
    $buf = New-Object byte[] 262144
    while ($true) { $sb = New-Object Text.StringBuilder
      do { $r = $ws.ReceiveAsync([ArraySegment[byte]]::new($buf), [Threading.CancellationToken]::None); if (!$r.Wait(10000)) { return $null }; [void]$sb.Append([Text.Encoding]::UTF8.GetString($buf, 0, $r.Result.Count)) } while (!$r.Result.EndOfMessage)
      $m = $sb.ToString() | ConvertFrom-Json; if ($m.id -eq $script:cid) { return $m } } }
  function Eval($ws, [string]$e) { (Send $ws 'Runtime.evaluate' @{ expression = $e; returnByValue = $true }).result.result.value }
  function Navigate([string]$path) { $w = Page; [void](Send $w 'Page.navigate' @{ url = "$origin$path" }); $w.Dispose(); Start-Sleep 2; return (Page) }
  function TypeText($ws, [string]$text) { foreach ($c in $text.ToCharArray()) { $s = [string]$c
    [void](Send $ws 'Input.dispatchKeyEvent' @{ type = 'keyDown'; key = $s; text = $s; unmodifiedText = $s }); [void](Send $ws 'Input.dispatchKeyEvent' @{ type = 'keyUp'; key = $s }); Start-Sleep -Milliseconds 60 } }
  function Key($ws, [string]$key, [int]$vk) {
    [void](Send $ws 'Input.dispatchKeyEvent' @{ type = 'rawKeyDown'; key = $key; code = $key; windowsVirtualKeyCode = $vk; nativeVirtualKeyCode = $vk })
    [void](Send $ws 'Input.dispatchKeyEvent' @{ type = 'keyUp'; key = $key; code = $key; windowsVirtualKeyCode = $vk; nativeVirtualKeyCode = $vk }); Start-Sleep -Milliseconds 120 }
  function ClickElement($ws, [string]$id) {   # a trusted click (DevTools Input domain) in the element's middle
    $r = Eval $ws "(function(){var e=document.getElementById('$id');e.scrollIntoView({block:'center'});var r=e.getBoundingClientRect();return Math.round(r.left+r.width/2)+','+Math.round(r.top+r.height/2);})()"
    $x, $y = ($r -split ',') | ForEach-Object { [int]$_ }
    foreach ($t in 'mousePressed', 'mouseReleased') { [void](Send $ws 'Input.dispatchMouseEvent' @{ type = $t; x = $x; y = $y; button = 'left'; clickCount = 1 }) }; Start-Sleep -Milliseconds 150 }
  function WaitWindow([string]$cls, [uint32]$hostPid, [int]$ms = 3000) { $t = [Environment]::TickCount; while ([Environment]::TickCount - $t -lt $ms) { $h = [SR]::Find($cls, $hostPid); if ($h -ne [IntPtr]::Zero) { return $h }; Start-Sleep -Milliseconds 100 }; return [IntPtr]::Zero }
  function WaitLog([string]$pattern, [int]$ms = 15000) { $t = [Environment]::TickCount; while ([Environment]::TickCount - $t -lt $ms) { if ((Get-Content $hostLog -Raw -ErrorAction SilentlyContinue) -match $pattern) { return $true }; Start-Sleep -Milliseconds 200 }; return $false }
  $l = $null
  try {
    $l = Start-Listen 'forms'
    Use-AgentGuardBrowser { Start-Process -FilePath $hostExe -WorkingDirectory $hostDir }; $hp = 0; for ($i = 0; $i -lt 40 -and !$hp; $i++) { Start-Sleep -Milliseconds 250; $hp = HostPids | Select-Object -First 1 }
    Check ([bool]$hp) 'host started through the agent guard (BROWSER_ANNOTATIONS_TEST=1, empty agent folders, profile under build\)'
    Check (WaitLog 'E2E BOUND certificate decisions cleared' 20000) 'host ready (product code, fixture pin only)'
    Check (WaitLog 'FORMS world installed' 10000) 'the forms world is installed in the tab'
    $hwnd = (Get-Process -Id $hp).MainWindowHandle; [void][SR]::Front($hwnd, [uint32]$hp); "     window DPI: $([SR]::GetDpiForWindow($hwnd))"
    # B1. The list under an e-mail field: its arrival, then the row chosen with the Down arrow.
    $ws = Navigate '/polar'; ClickElement $ws 'email'; $mark1 = (Get-Content $l.Log).Count; TypeText $ws 'va'
    $list = WaitWindow 'BrowserFieldList' $hp
    Check ($list -ne [IntPtr]::Zero) 'typing « va » in the e-mail field opens our list'
    Start-Sleep -Milliseconds 900; if ($list -ne [IntPtr]::Zero) { [SR]::Capture($list, "$evidence\field-list.png") }
    Key $ws 'ArrowDown' 40; Start-Sleep -Milliseconds 900; Key $ws 'Escape' 27; Start-Sleep -Milliseconds 400
    $mark2 = (Get-Content $l.Log).Count; $ws.Dispose()
    # B2. A refused form: « Continuer avec l'e-mail » with the required field empty.
    $ws = Navigate '/polar'; Start-Sleep -Milliseconds 500; $mark3 = (Get-Content $l.Log).Count
    ClickElement $ws 'go'
    $bubble = WaitWindow 'BrowserValidationBubble' $hp
    Check ($bubble -ne [IntPtr]::Zero) 'the refused form shows our validation bubble'
    Start-Sleep -Milliseconds 2500; if ($bubble -ne [IntPtr]::Zero) { [SR]::Capture($bubble, "$evidence\validation-bubble.png") }
    $reason = Eval $ws "document.getElementById('email').validationMessage"; "     the page's reason: $reason"
    $ws.Dispose()
  } finally {
    $lines = if ($l) { Stop-Listen $l } else { @() }
    foreach ($p in HostPids) { Stop-Process -Id $p -Force -ErrorAction SilentlyContinue }
    if ($server -and !$server.HasExited) { Stop-Process -Id $server.Id -Force }
    Remove-Item Env:BROWSER_E2E_PIN_MANIFEST, Env:WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS -ErrorAction SilentlyContinue
    Remove-Item $pki -Recurse -Force -ErrorAction SilentlyContinue
    if (Test-Path $hostLog) { Get-Content $hostLog | Where-Object { $_ -match 'FORMS' } | Set-Content (Join-Path $evidence 'host-log-forms.txt') -Encoding utf8 }
  }
  $hostPid = "$hp"
  $listPart = @($lines[$mark1..($mark2 - 1)]); $formPart = @($lines[$mark3..($lines.Count - 1)])
  $listNotes = @(Events $listPart 'NOTE' | Where-Object { $_.pid -eq $hostPid })
  "     list notifications:"; foreach ($n in $listNotes) { "       $($n.ms) ms  [$($n.fields[2])] $($n.fields[-1])" }
  Check (@($listNotes | Where-Object { $_.fields[-1] -match '^2 (suggestions enregistr|saved suggestions)' }).Count -eq 1) 'the list''s arrival is said once: « 2 suggestions enregistrées, choisissez avec les flèches haut et bas »'
  # the place is the row's place in the ↓ ↑ ring, the footer « Gérer la saisie automatique » included (tests/form_memory_test.cpp)
  Check (@($listNotes | Where-Object { $_.fields[-1] -match '@example\.(com|org), 1 (sur|of) \d+$' }).Count -eq 1) 'the row chosen with the Down arrow is said with its place: « <e-mail>, 1 sur <rows> »'
  $listTree = @($listPart | Where-Object { $_ -match "TREE`tBrowserFieldList`t" })
  "     list tree:"; $listTree | Select-Object -First 4 | ForEach-Object { "       $_" }
  Check (@($listTree | Where-Object { $_ -match "TREE`tBrowserFieldList`t\d`tListItem`t" }).Count -ge 2) 'the list''s rows are in its tree'
  # The page's own accessibility must be on for this proof to mean anything: a screen reader reads the browser's tree,
  # and Chromium answers (and raises its own events) only after such a read. The listener reads it every 2 s (TOUCH).
  $touched = @(Events $lines 'TOUCH' | ForEach-Object { [int](($_.process -split ' ')[0]) } | Measure-Object -Maximum).Maximum
  Check ($touched -ge 10) "the browser's tree was read as a screen reader does, the page's elements included ($touched elements)"
  $ours = @(Events $formPart 'NOTE' | Where-Object { $_.pid -eq $hostPid -and $_.fields[2] -eq 'FieldCheck' })
  "     our bubble said:"; foreach ($n in $ours) { "       $($n.ms) ms  $($n.fields[-1])" }
  Check ($ours.Count -eq 1) 'the refused form''s reason is said once, by our bubble'
  # Anything else that carries the reason, in our words or the page's: another notification, a live region, an alert, or
  # the focused element's name, help or description (what Narrator reads when the page moves the focus to the field).
  $texts = @(@($reason) + @($ours | ForEach-Object { $_.fields[-1] }) | Where-Object { $_ } | ForEach-Object { [regex]::Escape($_.Trim().TrimEnd('.')) })
  $other = @($formPart | Where-Object { $_ -match "`t(NOTE|LIVE|ALERT|FOCUS)`t" -and $_ -notmatch "`tFieldCheck`t" } | Where-Object { $l = $_; @($texts | Where-Object { $l -match $_ }).Count -gt 0 })
  "     the reason anywhere else:"; foreach ($x in $other) { "       $x" }
  "     other speech after the click (any process):"; @($formPart | Where-Object { $_ -match "`t(NOTE|LIVE|ALERT)`t" -and $_ -notmatch "`tFieldCheck`t" }) | Select-Object -First 8 | ForEach-Object { "       $_" }
  "     focus changes after the click:"; @($formPart | Where-Object { $_ -match "`tFOCUS`t" }) | Select-Object -First 6 | ForEach-Object { "       $_" }
  Check ($other.Count -eq 0) "the page does not say it a second time (the page's « $reason » nowhere else: no notification, live region, alert, or focused-field text)"
}
"     evidence: $evidence"
if ($script:fails) { "FAIL screen-reader QA: $script:fails"; exit 1 } else { 'PASS screen-reader QA (update card, list under a field, refused form)' }
