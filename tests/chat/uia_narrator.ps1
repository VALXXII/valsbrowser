# UI Automation as a screen reader reads it (read only), kept running for tests/chat/chat_qa_narrator.py: one command per
# line on stdin, one JSON line + "END" on stdout. Needles and ids are ASCII (the console's input code page is not UTF-8).
#   focus <pid>               the element that has the keyboard, system wide: name, control type, the words Windows gives
#                             for its type, its states — and whether it is in one of <pid>'s windows (its ancestors)
#   find <pid> <needle>       elements of <pid>'s visible top-level windows whose Name contains <needle> (12 at most):
#                             type, live setting (its own and the strongest among its 8 nearest ancestors), enabled,
#                             focusable, off screen, the class of its top-level window
#   ids <pid> <id,id,...>     elements by AutomationId: name, type, enabled, off screen
#   quit
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
Add-Type @"
using System; using System.Collections.Generic; using System.Runtime.InteropServices;
public static class NarrTops {
  delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  public static List<IntPtr> Of(uint pid) { var o = new List<IntPtr>(); EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p); if (p == pid && IsWindowVisible(h)) o.Add(h); return true; }, IntPtr.Zero); return o; }
}
"@
$all = [System.Windows.Automation.Condition]::TrueCondition
$sub = [System.Windows.Automation.TreeScope]::Subtree
$raw = [System.Windows.Automation.TreeWalker]::RawViewWalker
$liveProp = $null
try { $liveProp = [System.Windows.Automation.AutomationElementIdentifiers]::LiveSettingProperty } catch {}
function Live($e) { if ($liveProp -eq $null) { return -1 }; try { return [int]$e.GetCurrentPropertyValue($liveProp) } catch { return -1 } }
function Cut([string]$s, [int]$n) { if ($s -eq $null) { return "" }; $s = $s -replace "[\r\n\t]", " "; if ($s.Length -gt $n) { return $s.Substring(0, $n) }; return $s }
function Describe($e) {
    $o = @{ name = ""; type = ""; localized = ""; cls = ""; aid = ""; enabled = $false; focusable = $false; offscreen = $true; live = -1; expand = "" }
    try { $c = $e.Current; $o.name = Cut $c.Name 160; $o.type = ($c.ControlType.ProgrammaticName -replace "ControlType\.", ""); $o.localized = Cut $c.LocalizedControlType 40
          $o.cls = Cut $c.ClassName 60; $o.aid = Cut $c.AutomationId 60; $o.enabled = [bool]$c.IsEnabled; $o.focusable = [bool]$c.IsKeyboardFocusable; $o.offscreen = [bool]$c.IsOffscreen } catch {}
    $o.live = Live $e
    try { $p = $null; if ($e.TryGetCurrentPattern([System.Windows.Automation.ExpandCollapsePattern]::Pattern, [ref]$p)) { $o.expand = $p.Current.ExpandCollapseState.ToString() } } catch {}
    return $o
}
while ($true) {
    $line = [Console]::In.ReadLine()
    if ($line -eq $null -or $line -eq "quit") { break }
    $parts = $line -split " ", 3
    try {
        if ($parts[0] -eq "focus") {
            $sw = [System.Diagnostics.Stopwatch]::StartNew()
            $e = [System.Windows.Automation.AutomationElement]::FocusedElement
            $o = Describe $e; $o.ours = $false; $o.path = @(); $up = $e
            for ($i = 0; $i -lt 40 -and $up -ne $null; $i++) {
                try { if ([uint32]$up.Current.ProcessId -eq [uint32]$parts[1]) { $o.ours = $true }
                      $n = Cut $up.Current.Name 60; if ($n -ne "" -and $i -gt 0 -and $o.path.Count -lt 8) { $o.path += $n } } catch {}
                try { $up = $raw.GetParent($up) } catch { $up = $null }
            }
            $o.ms = $sw.ElapsedMilliseconds
            ConvertTo-Json -InputObject $o -Compress -Depth 4
        } elseif ($parts[0] -eq "find") {
            $out = @(); $needle = $parts[2]
            foreach ($h in [NarrTops]::Of([uint32]$parts[1])) {
                try {
                    $top = [System.Windows.Automation.AutomationElement]::FromHandle($h); $topCls = $top.Current.ClassName
                    foreach ($x in $top.FindAll($sub, $all)) {
                        $nm = ""; try { $nm = $x.Current.Name } catch {}
                        if (-not $nm -or -not $nm.Contains($needle)) { continue }
                        $o = Describe $x; $o.window = $topCls; $o.liveUp = $o.live; $up = $x
                        for ($i = 0; $i -lt 8; $i++) { try { $up = $raw.GetParent($up) } catch { $up = $null }; if ($up -eq $null) { break }; $l = Live $up; if ($l -gt $o.liveUp) { $o.liveUp = $l } }
                        $out += $o
                        if ($out.Count -ge 12) { break }
                    }
                } catch {}
                if ($out.Count -ge 12) { break }
            }
            ConvertTo-Json -InputObject @($out) -Compress -Depth 4
        } elseif ($parts[0] -eq "ids") {
            $ids = $parts[2] -split ","; $out = @{}
            foreach ($h in [NarrTops]::Of([uint32]$parts[1])) {
                try { $top = [System.Windows.Automation.AutomationElement]::FromHandle($h)
                      foreach ($x in $top.FindAll($sub, $all)) { $aid = ""; try { $aid = $x.Current.AutomationId } catch {}
                          if ($aid -and ($ids -contains $aid) -and -not $out.ContainsKey($aid)) { $out[$aid] = Describe $x } } } catch {}
            }
            ConvertTo-Json -InputObject $out -Compress -Depth 4
        } else { '{"error":"unknown command"}' }
    } catch { '{"error":"' + (Cut $_.Exception.Message 200).Replace('\', '/').Replace('"', "'") + '"}' }
    "END"
    [Console]::Out.Flush()
}
