param([string]$Build = 'build/builder-dupliquer-onglet', [string]$Fixture = 'build/e2e-duplicate-tab', [string]$Out = 'build/e2e-duplicate-tab-out')
# Real app, real window (the test server's desktop, its screen lock held by the caller): « Dupliquer l'onglet »
# (Paper « 27 · Dupliquer l'onglet » A).
#   1. right click on a tab -> the menu: the duplicate row right under « Actualiser », above « Copier le lien »;
#      captures of the menu over a light and a dark page (rest and the row hovered);
#   2. the row clicked -> the copy right of the original, active; the original stays in place; Back greyed in the copy;
#      the scroll position comes back (pixels of the page compared with the original's);
#   3. Ctrl+Maj+K from the page (AcceleratorKeyPressed) and from the chrome (F6) -> one more copy right of the active tab;
#   4. split view with room -> the copy joins it (log « TABS duplicated into the split view »), no room -> a plain tab;
#   5. the annotation mode on the original -> the copy active, the mode off (log « ANNOTATE mode off (tab change) »).
# Throwaway copy of the build (portable: its profile beside it), LOCALAPPDATA under the fixture, pages from a local
# server on 127.0.0.1 only, no agent (tests/agent-guard/agent-guard.ps1), every process in a job object that dies with
# this script (tests/e2e/job_guard.ps1); only this fixture's processes are stopped (exact path).
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
. "$PSScriptRoot\job_guard.ps1"
. "$PSScriptRoot\..\agent-guard\agent-guard.ps1"
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class DupW {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, uint d, UIntPtr e);
  [DllImport("user32.dll")] public static extern bool SystemParametersInfoW(uint a, uint p, ref int v, uint w);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
  public static void Click(int x, int y, bool right) { SetCursorPos(x, y); System.Threading.Thread.Sleep(120); mouse_event(right ? 0x0008u : 0x0002u, 0, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(60); mouse_event(right ? 0x0010u : 0x0004u, 0, 0, 0, UIntPtr.Zero); }
  public static int Animations() { int v = 0; SystemParametersInfoW(0x1042, 0, ref v, 0); return v; }
}
'@
$fails = 0; function Check([bool]$ok, [string]$what) { if ($ok) { "ok   $what" } else { "FAIL $what"; $script:fails++ } }
"     animations in windows (SPI_GETCLIENTAREAANIMATION): $([DupW]::Animations())"
if (Test-Path $Fixture) { Remove-Item -Recurse -Force $Fixture }
New-Item -ItemType Directory -Force $Fixture, $Out | Out-Null
Copy-Item -Recurse -Force (Join-Path $Build '*') $Fixture
Get-ChildItem $Fixture -Include 'profile', 'sessions', '*.log', 'session', 'settings' -Force -ErrorAction SilentlyContinue | Remove-Item -Recurse -Force -ErrorAction SilentlyContinue
$fx = (Resolve-Path $Fixture).Path; $exe = Join-Path $fx 'browser.exe'; $logPath = Join-Path $fx 'prototype.log'
$pagesDir = Join-Path $fx 'pages'; New-Item -ItemType Directory -Force $pagesDir | Out-Null
function Page([string]$file, [string]$title, [string]$bg, [string]$ink) {
  $sections = (1..40 | ForEach-Object { "<section style='height:220px;border-top:4px solid $ink;font:bold 64px sans-serif;padding:16px'>$title $_</section>" }) -join ''
  Set-Content -Encoding UTF8 (Join-Path $pagesDir $file) "<!doctype html><html><head><meta charset='utf-8'><title>$title</title></head><body style='margin:0;background:$bg;color:$ink'>$sections</body></html>"
}
Page 'clair.html' 'Clair' '#ffffff' '#202020'; Page 'sombre.html' 'Sombre' '#121212' '#e8e8e8'; Page 'trois.html' 'Trois' '#f4efe6' '#3a2a10'
$port = Get-Random -Minimum 20000 -Maximum 40000
$server = Start-Process python -ArgumentList '-m', 'http.server', $port, '--bind', '127.0.0.1', '--directory', $pagesDir -PassThru -WindowStyle Hidden
Start-Sleep 2
$url = "http://127.0.0.1:$port"
function Fixture-Pids { Get-CimInstance Win32_Process -Filter "Name='browser.exe'" | Where-Object { $_.ExecutablePath -and ($_.ExecutablePath -ieq $exe) } | ForEach-Object { $_.ProcessId } }
$UIA = [Windows.Automation.AutomationElement]; $TS = [Windows.Automation.TreeScope]
function Cond($prop, $value) { New-Object Windows.Automation.PropertyCondition($prop, $value) }
function Main-Element { $UIA::FromHandle($proc.MainWindowHandle) }
function Tabs {
  $all = (Main-Element).FindAll($TS::Descendants, (Cond $UIA::AutomationIdProperty 'Tab'))
  $list = @(); foreach ($t in $all) { $r = $t.Current.BoundingRectangle; $sel = $false; try { $sel = $t.GetCurrentPattern([Windows.Automation.SelectionItemPattern]::Pattern).Current.IsSelected } catch {}; $list += [pscustomobject]@{ Name = $t.Current.Name; X = $r.X; Y = $r.Y; Rect = $r; Selected = $sel } }
  @($list | Sort-Object Y, X)
}
function Tab-Line { (Tabs | ForEach-Object { if ($_.Selected) { "[$($_.Name)]" } else { $_.Name } }) -join ' | ' }
function Active-Index { $t = Tabs; for ($i = 0; $i -lt $t.Count; $i++) { if ($t[$i].Selected) { return $i } }; -1 }
function Click-Tab([int]$i, [bool]$right = $false) { $r = (Tabs)[$i].Rect; [DupW]::Click([int]($r.X + 30), [int]($r.Y + $r.Height / 2), $right) }
function Menu-Items {
  $root = [Windows.Automation.AutomationElement]::RootElement
  $items = $root.FindAll($TS::Descendants, (Cond $UIA::ControlTypeProperty ([Windows.Automation.ControlType]::MenuItem)))
  @($items | Where-Object { $_.Current.ProcessId -eq $proc.Id } | Sort-Object { $_.Current.BoundingRectangle.Y })
}
function Wait-Menu { for ($i = 0; $i -lt 30; $i++) { $m = Menu-Items; if ($m.Count -gt 3) { return $m }; Start-Sleep -Milliseconds 150 }; @() }
function Shot([System.Windows.Rect]$r, [string]$name, [int]$margin = 16) {
  $x = [int]$r.X - $margin; $y = [int]$r.Y - $margin; $w = [int]$r.Width + 2 * $margin; $h = [int]$r.Height + 2 * $margin
  $bmp = New-Object System.Drawing.Bitmap $w, $h; $g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen($x, $y, 0, 0, $bmp.Size); $g.Dispose()
  $bmp.Save((Join-Path $Out "$name.png"), [System.Drawing.Imaging.ImageFormat]::Png); $bmp
}
function Window-Rect { $r = New-Object DupW+RECT; [void][DupW]::GetWindowRect($proc.MainWindowHandle, [ref]$r); New-Object System.Windows.Rect($r.Left, $r.Top, ($r.Right - $r.Left), ($r.Bottom - $r.Top)) }
function Page-Rect { $w = Window-Rect; New-Object System.Windows.Rect(($w.X + 40), ($w.Y + 200), 600, 400) }   # inside the page, under the chrome
function Diff($a, $b) { $n = 0; [double]$sum = 0; $a = @($a)[-1]; $b = @($b)[-1]; for ($y = 0; $y -lt $a.Height; $y += 8) { for ($x = 0; $x -lt $a.Width; $x += 8) { $p = $a.GetPixel($x, $y); $q = $b.GetPixel($x, $y); $sum += [math]::Abs($p.R - $q.R) + [math]::Abs($p.G - $q.G) + [math]::Abs($p.B - $q.B); $n++ } }; $sum / [math]::Max(1, $n) }
function Log-Has([string]$text) { (Test-Path $logPath) -and (Select-String -Path $logPath -SimpleMatch $text -Quiet) }
function Log-Count([string]$text) { if (Test-Path $logPath) { @(Select-String -Path $logPath -SimpleMatch $text).Count } else { 0 } }
function Keys([string]$k) { [System.Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds 900 }
function Front { [void][DupW]::SetForegroundWindow($proc.MainWindowHandle); Start-Sleep -Milliseconds 300 }
$env:LOCALAPPDATA = Join-Path $fx 'lad'; New-Item -ItemType Directory -Force $env:LOCALAPPDATA | Out-Null
$env:BROWSER_NO_ONBOARDING = '1'
try {
  $proc = $null
  Use-AgentGuardBrowser { $script:proc = Start-Process -FilePath $exe -ArgumentList "$url/clair.html" -WorkingDirectory $fx -PassThru }
  for ($i = 0; $i -lt 80 -and $proc.MainWindowHandle -eq 0; $i++) { Start-Sleep -Milliseconds 250; $proc.Refresh() }
  Check ($proc.MainWindowHandle -ne 0) 'the window is shown'
  [void][DupW]::ShowWindow($proc.MainWindowHandle, 3); Start-Sleep 3; Front
  foreach ($p in 'sombre.html', 'trois.html') { Use-AgentGuardBrowser { Start-Process -FilePath $exe -ArgumentList "$url/$p" -WorkingDirectory $fx | Out-Null }; Start-Sleep 3 }
  Front; "     tabs: $(Tab-Line)"
  Check ((Tabs).Count -eq 3) 'three tabs (Clair, Sombre, Trois)'

  # 1. The menu on « Clair » (light page): rows, captures at rest and with the row hovered.
  Click-Tab 0; Start-Sleep 1
  $pr = Page-Rect; [DupW]::Click([int]$pr.X + 300, [int]$pr.Y + 200, $false); Start-Sleep -Milliseconds 400
  Keys '{PGDN}'; Keys '{PGDN}'; Keys '{PGDN}'; Start-Sleep 1
  $orig = Shot (Page-Rect) 'page-original-scrolled' 0
  Click-Tab 0 $true; $m = Wait-Menu
  $names = @($m | ForEach-Object { $_.Current.Name })
  "     menu rows: $($names -join ' / ')"
  Check (@($names | Where-Object { $_.Contains([string][char]39) }).Count -eq 0) 'menu: no straight apostrophe in its French labels'
  Check ($names.Count -ge 4 -and $names[0] -like 'Nouvel onglet*' -and $names[1] -like 'Actualiser*' -and $names[2] -like "Dupliquer l$([char]0x2019)onglet*" -and $names[3] -like 'Copier le lien*') 'menu: the duplicate row right under « Actualiser », above « Copier le lien »'
  $menuEl = [Windows.Automation.AutomationElement]::RootElement.FindFirst($TS::Descendants, (New-Object Windows.Automation.AndCondition((Cond $UIA::ControlTypeProperty ([Windows.Automation.ControlType]::Menu)), (Cond $UIA::ProcessIdProperty $proc.Id))))
  $mr = if ($menuEl) { $menuEl.Current.BoundingRectangle } else { New-Object System.Windows.Rect(0, 0, 400, 600) }
  "     menu box: $($mr.Width) x $($mr.Height) px"
  Start-Sleep -Milliseconds 400; [void](Shot $mr 'menu-light-rest' 24)
  $dupRow = $m | Where-Object { $_.Current.Name -like 'Dupliquer*' } | Select-Object -First 1
  $rr = $dupRow.Current.BoundingRectangle; [void][DupW]::SetCursorPos([int]($rr.X + 60), [int]($rr.Y + $rr.Height / 2)); Start-Sleep -Milliseconds 500
  [void](Shot $mr 'menu-light-hover' 24)
  [DupW]::Click([int]($rr.X + 60), [int]($rr.Y + $rr.Height / 2), $false); Start-Sleep 4
  "     tabs: $(Tab-Line)"
  $t = Tabs
  Check ($t.Count -eq 4 -and $t[0].Name -eq 'Clair' -and $t[1].Name -eq 'Clair' -and $t[2].Name -eq 'Sombre' -and (Active-Index) -eq 1) 'menu: the copy right of the original, active, the original in place'
  $back = (Main-Element).FindFirst($TS::Descendants, (Cond $UIA::NameProperty 'Précédent'))
  Check ($back -and -not $back.Current.IsEnabled) "the copy: Back greyed (history not copied)$(if ($back) { '' } else { ' [Back not found]' })"
  $copyShot = Shot (Page-Rect) 'page-copy' 0; $d = [double](@(Diff $orig $copyShot)[-1])
  Check ($d -lt 12) "scroll restored in the copy (mean pixel difference with the original: $([math]::Round($d, 1)))"
  [void](Shot (Window-Rect) 'result-after-menu' 0)

  # Dark page: the same menu over « Sombre ».
  Click-Tab 2; Start-Sleep 1; Click-Tab 2 $true; $m = Wait-Menu
  $menuEl = [Windows.Automation.AutomationElement]::RootElement.FindFirst($TS::Descendants, (New-Object Windows.Automation.AndCondition((Cond $UIA::ControlTypeProperty ([Windows.Automation.ControlType]::Menu)), (Cond $UIA::ProcessIdProperty $proc.Id))))
  if ($menuEl) { $mr = $menuEl.Current.BoundingRectangle }
  Start-Sleep -Milliseconds 400; [void](Shot $mr 'menu-dark-rest' 24)
  $dupRow = Menu-Items | Where-Object { $_.Current.Name -like 'Dupliquer*' } | Select-Object -First 1
  if ($dupRow) { $rr = $dupRow.Current.BoundingRectangle; [void][DupW]::SetCursorPos([int]($rr.X + 60), [int]($rr.Y + $rr.Height / 2)); Start-Sleep -Milliseconds 500; [void](Shot $mr 'menu-dark-hover' 24) }
  Keys '{ESC}'; Start-Sleep -Milliseconds 500

  # 3. Ctrl+Maj+K from the page, then from the chrome (F6).
  $before = (Tabs).Count; $pr = Page-Rect; [DupW]::Click([int]$pr.X + 300, [int]$pr.Y + 200, $false); Start-Sleep -Milliseconds 400
  $ai = Active-Index; Keys '^+k'; Start-Sleep 2
  Check ((Tabs).Count -eq $before + 1 -and (Active-Index) -eq $ai + 1 -and (Tabs)[$ai + 1].Name -eq (Tabs)[$ai].Name) "Ctrl+Maj+K in the page: a copy right of the active tab, active ($(Tab-Line))"
  $before = (Tabs).Count; $ai = Active-Index; Keys '{F6}'; Keys '^+k'; Start-Sleep 2
  Check ((Tabs).Count -eq $before + 1 -and (Active-Index) -eq $ai + 1) "Ctrl+Maj+K from the chrome: a copy right of the active tab, active ($(Tab-Line))"
  Keys '{ESC}'

  # 4. Split view: « Trois » placed right of the shown page from its tab menu, then Ctrl+Maj+K twice (room for 3, not 4).
  $tl = Tabs; $trois = -1; for ($i = 0; $i -lt $tl.Count; $i++) { if ($tl[$i].Name -eq 'Trois') { $trois = $i } }
  Click-Tab ($trois - 1); Start-Sleep 1; Click-Tab $trois $true; $m = Wait-Menu
  $right = $m | Where-Object { $_.Current.Name -like 'À droite*' } | Select-Object -First 1
  if ($right) { $rr = $right.Current.BoundingRectangle; [DupW]::Click([int]($rr.X + 40), [int]($rr.Y + $rr.Height / 2), $false); Start-Sleep 2 } else { Keys '{ESC}' }
  Check ($null -ne $right) 'split: « À droite » found in the tab menu'
  [void](Shot (Window-Rect) 'split-before' 0)
  $n1 = Log-Count 'TABS duplicated into the split view'; Front; Keys '^+k'; Start-Sleep 3
  Check ((Log-Count 'TABS duplicated into the split view') -eq $n1 + 1) "split with room: the copy joins the split view ($(Tab-Line))"
  [void](Shot (Window-Rect) 'split-three' 0)
  $n2 = Log-Count 'TABS duplicated'; Keys '^+k'; Start-Sleep 3
  Check ((Log-Count 'TABS duplicated') -eq $n2 + 1 -and (Log-Count 'TABS duplicated into the split view') -eq $n1 + 1) "split without room: a plain tab right of the group ($(Tab-Line))"
  [void](Shot (Window-Rect) 'split-no-room' 0)

  # 5. The annotation mode on a tab, then Ctrl+Maj+K: the copy active, the mode off, not on the copy.
  Click-Tab 0; Start-Sleep 1; $on = Log-Count 'ANNOTATE mode on'; Keys '^+a'; Start-Sleep 3
  $modeOn = (Log-Count 'ANNOTATE mode on') -gt $on
  Check $modeOn 'annotation: the mode on (Ctrl+Maj+A)'
  [void](Shot (Window-Rect) 'annotation-on' 0)
  # The mode's first-time tutorial keeps every key while it is open (AnnotationSurfaceFocus): « Plus tard » first.
  $later = [Windows.Automation.AutomationElement]::RootElement.FindFirst($TS::Descendants, (New-Object Windows.Automation.AndCondition((Cond $UIA::NameProperty 'Plus tard'), (Cond $UIA::ProcessIdProperty $proc.Id))))
  if ($later) { $lr = $later.Current.BoundingRectangle; [DupW]::Click([int]($lr.X + $lr.Width / 2), [int]($lr.Y + $lr.Height / 2), $false); Start-Sleep 2; '     annotation tutorial: « Plus tard »' }
  else { Keys '{ESC}'; '     annotation tutorial: « Plus tard » not found, Échap' }
  Front; Check ((Log-Count 'ANNOTATE mode off') -eq 0) 'annotation: the mode still on, tutorial set aside'
  [void](Shot (Window-Rect) 'annotation-ready' 0)
  $off = Log-Count 'ANNOTATE mode off (tab change)'; $on2 = Log-Count 'ANNOTATE mode on'; Keys '^+k'; Start-Sleep 3
  Check ((Log-Count 'ANNOTATE mode off (tab change)') -eq $off + 1 -and (Log-Count 'ANNOTATE mode on') -eq $on2 -and (Active-Index) -eq 1) "annotation: the copy active, the mode left with the original, not on the copy ($(Tab-Line))"
  [void](Shot (Window-Rect) 'annotation-after-duplicate' 0)
  if (Log-Has 'AGENTS') { Check (-not (Select-String -Path $logPath -Pattern 'AGENTS .* ready ' -Quiet)) 'no « AGENTS … ready » line in the log' }
} finally {
  foreach ($p in Fixture-Pids) { Stop-Process -Id $p -Force -ErrorAction SilentlyContinue }
  if ($server) { Stop-Process -Id $server.Id -Force -ErrorAction SilentlyContinue }
  if (Test-Path $logPath) { Copy-Item $logPath (Join-Path $Out 'prototype.log') }
}
if ($fails) { "$fails failure(s)"; exit 1 }
'duplicate-tab E2E: all checks passed'
