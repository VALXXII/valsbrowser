param([string]$Fixture = 'build/address-draft-app', [int]$Port = 8773, [string]$Evidence = '')
# QA 16/12 Adresse 2 on a REAL browser.exe: the text typed in the address field stays with its tab.
#   1. typed in tab A (its title changes every 400 ms), Ctrl+Tab to B: B's address in the field; Ctrl+Shift+Tab back to A:
#      the field has the keyboard again, with the typed text and its caret (before: A's address, the keyboard on the page);
#   2. typed, another application in front for 2 s while A's title keeps changing (Update() rewrote the hidden field):
#      the text is still there, and back in Browser the field has the keyboard with it;
#   3. Échap: the page's address again.
# A fresh copy of the fixture build runs in a new temporary root (its own profile root, disposable profile), with the
# repo's agent guard (BROWSER_ANNOTATIONS_TEST=1: no real agent CLI); only processes of that copy are touched (job object).
# Real window, real keys: take the server's screen lock first.
$ErrorActionPreference = 'Stop'
Set-Location (Split-Path -Parent (Split-Path -Parent $PSScriptRoot))
. "$PSScriptRoot\job_guard.ps1"
. "$PSScriptRoot\..\agent-guard\agent-guard.ps1"   # repo agent guard: no agent credential, the launch in test mode
$fix = (Resolve-Path $Fixture).Path
$root = Join-Path $env:TEMP ("browser-draftqa-" + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$script:fails = 0
function Check([bool]$ok, [string]$what) { if ($ok) { "ok   $what" } else { "FAIL $what"; $script:fails++ } }
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms
Add-Type @"
using System; using System.Text; using System.Runtime.InteropServices;
public static class Draftqa {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr p, IntPtr a, string cls, string name);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, out int w, out int l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] public static extern IntPtr SendText(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] static extern IntPtr GetText(IntPtr h, uint m, IntPtr w, StringBuilder l);
  [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] static extern void keybd_event(byte vk, byte scan, uint flags, UIntPtr extra);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [StructLayout(LayoutKind.Sequential)] public struct GUITHREADINFO { public int cbSize, flags; public IntPtr active, focus, capture, menuOwner, moveSize, caret; public RECT caretRect; }
  [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread, ref GUITHREADINFO info);
  public static IntPtr Find(uint pid, string cls) { IntPtr found = IntPtr.Zero; EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); var sb = new StringBuilder(128); GetClassName(h, sb, 128); if (p == pid && sb.ToString() == cls && IsWindowVisible(h)) { found = h; return false; } return true; }, IntPtr.Zero); return found; }
  public static string Text(IntPtr edit) { var sb = new StringBuilder(4096); GetText(edit, 0x000D, (IntPtr)4096, sb); return sb.ToString(); }   // WM_GETTEXT
  public static string Sel(IntPtr edit) { int a, b; SendMessage(edit, 0x00B0, out a, out b); return a + ".." + b; }                        // EM_GETSEL
  public static IntPtr Focus(IntPtr main) { uint pid; var info = new GUITHREADINFO(); info.cbSize = Marshal.SizeOf(typeof(GUITHREADINFO)); GetGUIThreadInfo(GetWindowThreadProcessId(main, out pid), ref info); return info.focus; }
  public static void Front(IntPtr h) { keybd_event(0x12, 0, 0, UIntPtr.Zero); keybd_event(0x12, 0, 2, UIntPtr.Zero); SetForegroundWindow(h); }   // Alt tap: the foreground lock lets go
  public static void Keys(params byte[] vks) { foreach (var k in vks) keybd_event(k, 0, 0, UIntPtr.Zero); System.Threading.Thread.Sleep(40); for (int i = vks.Length - 1; i >= 0; i--) keybd_event(vks[i], 0, 2, UIntPtr.Zero); }
}
"@
$AE = [System.Windows.Automation.AutomationElement]
function Procs { Get-CimInstance Win32_Process -Filter "Name='browser.exe'" | Where-Object { $_.ExecutablePath -like "$root\*" } }
function Main([int]$procId) { for ($i = 0; $i -lt 60; $i++) { $h = [Draftqa]::Find([uint32]$procId, 'LisiereBrowser'); if ($h -ne [IntPtr]::Zero) { return $h }; Start-Sleep -Milliseconds 250 }; throw "no window for $procId" }
function Address([int]$procId) {
  $cond = New-Object System.Windows.Automation.AndCondition((New-Object System.Windows.Automation.PropertyCondition($AE::ProcessIdProperty, $procId)), (New-Object System.Windows.Automation.PropertyCondition($AE::AutomationIdProperty, 'Address')))
  for ($i = 0; $i -lt 40; $i++) { $e = $AE::RootElement.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $cond); if ($e) { return $e }; Start-Sleep -Milliseconds 250 }
  throw "UIA Address not found for $procId"
}
$enc = New-Object System.Text.UTF8Encoding($false)
function W([string]$path, [string]$text) { New-Item -ItemType Directory -Force (Split-Path -Parent $path) | Out-Null; [IO.File]::WriteAllText($path, $text, $enc) }
$u = "http://127.0.0.1:$Port"
$VK_CONTROL = 0x11; $VK_SHIFT = 0x10; $VK_TAB = 0x09; $VK_ESCAPE = 0x1B

# Agent guard: no real Claude Code or Codex may start (repo rule); proven before the launch.
Check ((Get-Command Use-AgentGuardBrowser -ErrorAction SilentlyContinue) -ne $null) 'agent guard loaded before the launch'
New-Item -ItemType Directory -Force $root | Out-Null
robocopy $fix $root /E /NFL /NDL /NJH /NJS /NP /XD profile sessions profiles adblock favicons windows /XF profiles.txt session settings history downloads bookmarks prototype.log engine-args | Out-Null
W "$root\profiles.txt" "browser-profiles 1`nlast=default`np=default|house|0|0|1|Personnel`n"
W "$root\sessions\wsD" "browser-session-2`n0`n2`n`"$u/tick`"`n`"$u/show`"`n0`n"
W "$root\settings" "browser-settings 1`nrestore-tabs=1`nask-where-to-save=0`n"
$server = Start-Process python -ArgumentList "-I `"$PWD\tests\e2e\profiles_switch_server.py`" $Port" -PassThru -WindowStyle Hidden
Start-Sleep 1
"root: $root"
$form = $null
try {
  $p = $null; Use-AgentGuardBrowser { $script:p = Start-Process "$root\browser.exe" -ArgumentList '--profile default --restore-window wsD' -PassThru }; $p = $script:p
  $main = Main $p.Id; Start-Sleep 5
  $addr = Address $p.Id; $edit = [Draftqa]::FindWindowEx($main, [IntPtr]::Zero, 'Edit', $null)
  Check ($edit -ne [IntPtr]::Zero) 'native address EDIT found'
  [Draftqa]::Front($main); Start-Sleep -Milliseconds 500
  Check ([Draftqa]::GetForegroundWindow() -eq $main) 'Browser in front'

  # 1. Typed in A, Ctrl+Tab to B, back to A.
  $addr.SetFocus(); Start-Sleep -Milliseconds 400
  [Draftqa]::SendText($edit, 0x000C, [IntPtr]::Zero, 'lemonde.fr/pla') | Out-Null; [Draftqa]::SendMessage($edit, 0x00B1, [IntPtr]14, [IntPtr]14) | Out-Null
  Start-Sleep -Milliseconds 300
  [Draftqa]::Keys($VK_CONTROL, $VK_TAB); Start-Sleep -Milliseconds 1500
  $t = [Draftqa]::Text($edit)
  Check ($t -eq "$u/show") "tab B: the field holds B's address ($t)"
  Check ([Draftqa]::Focus($main) -ne $edit) 'tab B: the keyboard is not in the field'
  [Draftqa]::Keys($VK_CONTROL, $VK_SHIFT, $VK_TAB); Start-Sleep -Milliseconds 1200
  $t = [Draftqa]::Text($edit); $s = [Draftqa]::Sel($edit)
  Check ($t -eq 'lemonde.fr/pla') "back to tab A: the typed text is back ($t)"
  Check ([Draftqa]::Focus($main) -eq $edit -and [Draftqa]::IsWindowVisible($edit)) 'back to tab A: the field has the keyboard'
  Check ($s -eq '14..14') "back to tab A: the caret where it was ($s)"

  # 2. Another application in front for 2 s while A's title changes every 400 ms.
  [Draftqa]::SendText($edit, 0x000C, [IntPtr]::Zero, 'exemple.fr/rapport') | Out-Null; Start-Sleep -Milliseconds 300
  $form = New-Object System.Windows.Forms.Form; $form.Text = 'draft-qa other app'; $form.StartPosition = 'Manual'; $form.Location = New-Object System.Drawing.Point(40, 40); $form.Size = New-Object System.Drawing.Size(300, 120)
  $form.Show(); [Draftqa]::Front($form.Handle); [System.Windows.Forms.Application]::DoEvents(); Start-Sleep 2
  Check ([Draftqa]::GetForegroundWindow() -ne $main) 'another application in front'
  $t = [Draftqa]::Text($edit)
  Check ($t -eq 'exemple.fr/rapport') "away 2 s while the page changes: the typed text is kept ($t)"
  $form.Close(); $form.Dispose(); $form = $null
  [Draftqa]::Front($main); Start-Sleep -Milliseconds 1200
  $t = [Draftqa]::Text($edit)
  Check ($t -eq 'exemple.fr/rapport' -and [Draftqa]::Focus($main) -eq $edit) "back in Browser: the field has the keyboard and the text ($t)"

  # 3. Échap: the page's address again.
  [Draftqa]::Keys($VK_ESCAPE); Start-Sleep -Milliseconds 400; [Draftqa]::Keys($VK_ESCAPE); Start-Sleep -Milliseconds 800
  $t = [Draftqa]::Text($edit)
  Check ($t -eq "$u/tick") "Échap: the page's address again ($t)"
  Check ([Draftqa]::Focus($main) -ne $edit) 'Échap: the keyboard back on the page'

  Stop-Process -Id $p.Id -Force; Start-Sleep 2
  $log = Join-Path $root 'prototype.log'
  $ready = if (Test-Path $log) { Select-String -Path $log -Pattern 'AGENTS .* ready ' -SimpleMatch:$false } else { $null }
  Check (-not $ready) 'agent guard: no « AGENTS … ready <version> » line in the log'
} finally {
  if ($form) { $form.Close(); $form.Dispose() }
  Procs | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }
  if ($server -and !$server.HasExited) { Stop-Process -Id $server.Id -Force }
  Start-Sleep 1; Remove-Item $root -Recurse -Force -ErrorAction SilentlyContinue
}
if ($script:fails) { "$($script:fails) failure(s)"; exit 1 }
"PASS the address field's typed text stays with its tab (tab switch, another application, Échap)"
