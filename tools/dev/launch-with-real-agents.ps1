<#
.SYNOPSIS
    Lance un build de développement ou de preview AVEC les agents de cet ordinateur (Claude Code, Codex).

.DESCRIPTION
    Depuis le 26/11/2026, un build qui n'est pas la version publique (canal dev, previews, builds de test) ne cherche ni ne
    lance jamais les agents de cet ordinateur : le chat affiche « Pas installé ». Ce script démarre le build donné avec
    l'accord explicite BROWSER_CHAT_REAL_AGENT=1 (src/real-agents.h), posé pour ce lancement seulement : le navigateur
    retrouve alors Claude Code / Codex comme la version publique. La version publique installée n'en a pas besoin.

    Ne jamais l'utiliser dans un test : les tests n'utilisent que le faux agent (tests/agent-guard/agent_guard.py).

.PARAMETER Build
    Le dossier du build (celui qui contient browser.exe), ou browser.exe lui-même.

.PARAMETER Arguments
    Arguments passés tels quels au navigateur (une adresse, --private…).

.PARAMETER CreateShortcut
    Crée en plus un raccourci « Browser (mes agents) » sur le Bureau, qui relance ce script avec ce build.

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\dev\launch-with-real-agents.ps1 build\annotations-preview

.EXAMPLE
    powershell -NoProfile -ExecutionPolicy Bypass -File tools\dev\launch-with-real-agents.ps1 C:\Previews\browser-preview -CreateShortcut
#>
param(
    [Parameter(Mandatory = $true, Position = 0)][string]$Build,
    [Parameter(ValueFromRemainingArguments = $true)][string[]]$Arguments = @(),
    [switch]$CreateShortcut
)
$ErrorActionPreference = 'Stop'

$item = Get-Item -LiteralPath $Build
$exe = if ($item.PSIsContainer) { Join-Path $item.FullName 'browser.exe' } else { $item.FullName }
if (-not (Test-Path -LiteralPath $exe -PathType Leaf) -or [IO.Path]::GetFileName($exe) -ne 'browser.exe') {
    throw "Pas de browser.exe ici : $Build"
}
$dir = Split-Path -Parent $exe

$versionFile = Join-Path $dir 'version.json'
if (Test-Path -LiteralPath $versionFile) {
    $info = Get-Content -LiteralPath $versionFile -Raw -Encoding UTF8 | ConvertFrom-Json
    if ($info.channel -eq 'release') {
        Write-Host "Ce build est la version publique ($($info.version)) : il utilise déjà les agents de cet ordinateur."
    } else {
        Write-Host "Build $($info.channel) $($info.version) : lancé avec les agents de cet ordinateur."
    }
}

if ($CreateShortcut) {
    $desktop = [Environment]::GetFolderPath('Desktop')
    $link = Join-Path $desktop 'Browser (mes agents).lnk'
    $shell = New-Object -ComObject WScript.Shell
    $shortcut = $shell.CreateShortcut($link)
    $shortcut.TargetPath = Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe'
    $shortcut.Arguments = "-NoProfile -WindowStyle Hidden -ExecutionPolicy Bypass -File `"$PSCommandPath`" `"$dir`""
    $shortcut.WorkingDirectory = $dir
    $shortcut.IconLocation = "$exe,0"
    $shortcut.Description = 'Browser (build de développement) avec Claude Code / Codex de cet ordinateur'
    $shortcut.Save()
    Write-Host "Raccourci créé : $link"
}

# L'accord pour CE lancement seulement : posé le temps de démarrer le navigateur, puis l'état d'avant est remis (une
# console où le script a été lancé ne garde rien). Le mode test des scripts de test est retiré : avec lui le navigateur
# appliquerait leur garde-fou, pas l'accord.
$names = 'BROWSER_CHAT_REAL_AGENT', 'BROWSER_ANNOTATIONS_TEST', 'BROWSER_CHAT_FAKE_AGENT', 'BROWSER_CHAT_FAKE_AGENT_LAUNCH_ONLY'
$saved = @{}
foreach ($n in $names) { $saved[$n] = [Environment]::GetEnvironmentVariable($n, 'Process') }
try {
    foreach ($n in $names) { [Environment]::SetEnvironmentVariable($n, $null, 'Process') }
    [Environment]::SetEnvironmentVariable('BROWSER_CHAT_REAL_AGENT', '1', 'Process')
    if ($Arguments.Count -gt 0) {
        Start-Process -FilePath $exe -WorkingDirectory $dir -ArgumentList $Arguments | Out-Null
    } else {
        Start-Process -FilePath $exe -WorkingDirectory $dir | Out-Null
    }
} finally {
    foreach ($n in $names) { [Environment]::SetEnvironmentVariable($n, $saved[$n], 'Process') }
}
