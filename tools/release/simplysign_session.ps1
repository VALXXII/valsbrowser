# Opens / closes a Certum SimplySign Desktop session on a GitHub-hosted Windows runner, so that signtool can use the
# cloud code-signing certificate (tools/release/sign.py, --sign-name). design/installer-signing-options.md.
#
#   ./tools/release/simplysign_session.ps1 -Open     # install SimplySign Desktop, log in, wait for the certificate
#   ./tools/release/simplysign_session.ps1 -Close    # end the session (always run, even after a failure)
#
# STATUS: validated against the real account by the rehearsal of 30 Nov 2026 (run 46501064982): installer checked and
# installed, one login, the session open in 30 s, five files signed and accepted by Windows. The login goes through the
# application's own unattended switch, `SimplySignDesktop.exe /autologin <identifier> <one-time code>`, the method of
# the public projects that sign with Certum from GitHub Actions (Certum itself documents no unattended method, and may
# change it). A first rehearsal (run 46488910034) looked for a login window instead: the application shows none (it
# starts in the notification area).
# It is only run by the `sign` job of update-release.yml, itself OFF unless the repository variable RELEASE_SIGNING
# is "rehearsal" or "on". The first real runs must be rehearsals (nothing they produce is published).
#
# Inputs, environment only (never this script's arguments, never printed). The identifier and one six-digit code,
# valid once for 30 s, are given to the application on its command line, on a runner that is ours alone and is
# destroyed after the job:
#   CERTUM_SIMPLYSIGN_ID            the SimplySign account identifier (the e-mail address of the Certum account)
#   CERTUM_SIMPLYSIGN_TOTP_SECRET   the one-time-code secret of that account: either the otpauth:// text read from the
#                                   activation QR code, or its base32 `secret` alone
#   RELEASE_SIGNER_NAME             the subject name on the certificate (what Windows shows as the publisher)
# One login attempt only: a login that did not open the session is never retried here, in any form (repeated failures
# can lock the account), and two sessions must never overlap (the job has its own concurrency group).
#
# Run with Windows PowerShell 5.1 (`shell: powershell` in the workflow): the interpreter its tests use
# (tests/update-integration/test_release_tools.py), where the UI Automation assemblies are part of the system.
param([switch]$Open, [switch]$Close)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'   # Windows PowerShell draws a progress bar per block downloaded: minutes for the installer
Set-StrictMode -Version Latest

# The installer is pinned: version, SHA-256 and publisher, all three checked before it runs.
$Version = '9.4.4.92'
$InstallerUrl = "https://files.certum.eu/software/SimplySignDesktop/Windows/$Version/SimplySignDesktop-$Version-64-bit-en.msi"
$InstallerSha256 = '8ec420fc27798b86078b7bd02fe7152097e1b3005bab51820eaca8e57df84da3'
$InstallerPublisher = 'Asseco Data Systems S.A.'
$Exe = Join-Path $env:ProgramFiles 'Certum\SimplySign Desktop\SimplySignDesktop.exe'

function Get-Totp([string]$Secret, [long]$At = -1) {   # $At: a fixed Unix time, for the tests only
    # RFC 6238. The QR code's otpauth:// text carries the algorithm, digits and period; a bare secret uses SimplySign's
    # values as reported by the public projects (SHA-256, 6 digits, 30 s).
    $algorithm, $digits, $period, $seed = 'SHA256', 6, 30, $Secret.Trim()
    if ($seed -like 'otpauth://*') {
        # PowerShell's own conversion errors quote the value they could not read: an otpauth text that cannot be read
        # must never reach the log through one (GitHub masks the stored secret, not a part of it).
        $query = @{}
        try {
            foreach ($pair in ([uri]$seed).Query.TrimStart('?').Split('&')) { $k, $v = $pair.Split('=', 2); $query[$k.ToLowerInvariant()] = [uri]::UnescapeDataString($v) }
            if ($query.ContainsKey('algorithm')) { $algorithm = $query['algorithm'].ToUpperInvariant().Replace('-', '') }
            if ($query.ContainsKey('digits')) { $digits = [int]$query['digits'] }
            if ($query.ContainsKey('period')) { $period = [int]$query['period'] }
        } catch { throw 'the otpauth text cannot be read (its content is not shown)' }
        if (-not $query.ContainsKey('secret')) { throw 'the otpauth text has no secret' }
        if ($digits -lt 6 -or $digits -gt 8 -or $period -lt 15 -or $period -gt 120) { throw 'the otpauth text has unusual digits or period' }
        $seed = $query['secret']
    }
    $alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567'
    $bits = ''
    foreach ($c in $seed.ToUpperInvariant().Replace(' ', '').TrimEnd('=').ToCharArray()) {
        $i = $alphabet.IndexOf($c); if ($i -lt 0) { throw 'the one-time-code secret is not base32' }
        $bits += [Convert]::ToString($i, 2).PadLeft(5, '0')
    }
    $key = New-Object byte[] ([math]::Floor($bits.Length / 8))
    for ($i = 0; $i -lt $key.Length; $i++) { $key[$i] = [Convert]::ToByte($bits.Substring($i * 8, 8), 2) }
    # Never start with a code about to expire: the application still has to start and reach Certum with it.
    while ($At -lt 0 -and ($period - ([DateTimeOffset]::UtcNow.ToUnixTimeSeconds() % $period)) -lt 15) { Start-Sleep -Milliseconds 500 }
    $now = if ($At -ge 0) { $At } else { [DateTimeOffset]::UtcNow.ToUnixTimeSeconds() }
    $counter = [BitConverter]::GetBytes([long][math]::Floor($now / $period)); [array]::Reverse($counter)
    $hmac = switch ($algorithm) { 'SHA1' { New-Object System.Security.Cryptography.HMACSHA1 (, $key) } 'SHA512' { New-Object System.Security.Cryptography.HMACSHA512 (, $key) } default { New-Object System.Security.Cryptography.HMACSHA256 (, $key) } }
    $hash = $hmac.ComputeHash($counter)
    $offset = $hash[$hash.Length - 1] -band 0x0F
    # [int] first: a shift on a [byte] stays a byte in PowerShell.
    $code = (([int]$hash[$offset] -band 0x7F) -shl 24) -bor ([int]$hash[$offset + 1] -shl 16) -bor ([int]$hash[$offset + 2] -shl 8) -bor [int]$hash[$offset + 3]
    return ($code % [math]::Pow(10, $digits)).ToString().PadLeft($digits, '0')
}

function Find-Certificate([string]$Name) {
    # The name as the certificate shows it (« Open Source Developer <first name> <last name> », no comma), looked for
    # as it is in the subject: -like would read [ ] * ? as patterns, so they are escaped.
    $Name = [System.Management.Automation.WildcardPattern]::Escape($Name.Trim())
    Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.Subject -like "*$Name*" -and $_.HasPrivateKey -and ($_.EnhancedKeyUsageList.ObjectId -contains '1.3.6.1.5.5.7.3.3') -and $_.NotAfter -gt (Get-Date) } | Select-Object -First 1
}

if ($Close) {
    # Ends the session: the application is closed (only the one this job installed and started on this runner).
    Get-Process -Name 'SimplySignDesktop' -ErrorAction SilentlyContinue | ForEach-Object { try { $_.CloseMainWindow() | Out-Null; if (-not $_.WaitForExit(5000)) { $_.Kill() } } catch {} }
    Write-Host 'SimplySign session closed.'
    exit 0
}
if (-not $Open) { throw 'use -Open or -Close' }
if (-not $env:GITHUB_ACTIONS) { throw 'this script only runs on a GitHub Actions runner (it installs software and types credentials into a window)' }
foreach ($name in 'CERTUM_SIMPLYSIGN_ID', 'CERTUM_SIMPLYSIGN_TOTP_SECRET', 'RELEASE_SIGNER_NAME') {
    if (-not [Environment]::GetEnvironmentVariable($name)) { throw "$name is not set (environment `"release`" secrets / repository variable)" }
}

# 1. SimplySign Desktop, pinned and checked before it runs.
if (-not (Test-Path $Exe)) {
    $msi = Join-Path $env:RUNNER_TEMP "SimplySignDesktop-$Version.msi"
    Invoke-WebRequest -Uri $InstallerUrl -OutFile $msi -UseBasicParsing
    if ((Get-FileHash $msi -Algorithm SHA256).Hash -ne $InstallerSha256) { throw 'SimplySign Desktop installer: unexpected SHA-256 (not the pinned file)' }
    $signature = Get-AuthenticodeSignature $msi
    if ($signature.Status -ne 'Valid' -or $signature.SignerCertificate.Subject -notlike "*O=$InstallerPublisher*") { throw 'SimplySign Desktop installer: signature not valid or not from its publisher' }
    $install = Start-Process msiexec.exe -ArgumentList '/i', "`"$msi`"", '/qn', '/norestart' -Wait -PassThru
    if ($install.ExitCode -ne 0) { throw "SimplySign Desktop installation failed ($($install.ExitCode))" }
}
if (Find-Certificate $env:RELEASE_SIGNER_NAME) { Write-Host 'The certificate is already available.'; exit 0 }

# What the application shows, for the next adjustment when a login did not open the session: its windows and their
# controls by type and name. The content of a text field is never read, and the identifier is masked wherever a name
# carries it (GitHub masks the stored secrets too).
function Hide-Identifier([string]$Text) {
    $id = "$env:CERTUM_SIMPLYSIGN_ID".Trim()
    if ($id) { $Text = $Text.Replace($id, '<identifier>') }
    $Text
}
function Write-Windows {
    Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
    $ids = @(Get-Process -Name 'SimplySignDesktop' -ErrorAction SilentlyContinue | ForEach-Object { $_.Id })
    Write-Host "SimplySign Desktop processes: $($ids.Count)"
    $all = [System.Windows.Automation.Condition]::TrueCondition
    $shown = 0
    foreach ($window in [System.Windows.Automation.AutomationElement]::RootElement.FindAll([System.Windows.Automation.TreeScope]::Children, $all)) {
        if ($ids -notcontains $window.Current.ProcessId) { continue }
        Write-Host ('  window "' + (Hide-Identifier $window.Current.Name) + '"')
        foreach ($control in $window.FindAll([System.Windows.Automation.TreeScope]::Descendants, $all)) {
            if (++$shown -gt 80) { break }
            $type = $control.Current.ControlType.ProgrammaticName
            if ($control.Current.ControlType -eq [System.Windows.Automation.ControlType]::Edit) { Write-Host "    $type (content not shown)" }
            else { Write-Host ('    ' + $type + ' "' + (Hide-Identifier $control.Current.Name) + '"') }
        }
    }
}

# 2. Unattended settings of the application (preferences only, no credential): no login dialog at start, none when a
# program asks for the key (a lost session then fails at once instead of waiting for someone), nothing remembered.
$settings = 'HKCU:\Software\Certum\SimplySign'
New-Item -Path $settings -Force | Out-Null
foreach ($name in 'ShowLoginDialogOnStart', 'ShowLoginDialogOnAppRequest', 'RememberLastUserName', 'Autostart') {
    New-ItemProperty -Path $settings -Name $name -Value 0 -PropertyType DWord -Force | Out-Null
}

# 3. One login, by the application's own switch. Nothing of it is printed.
# An instance the installer may have started (never logged in: this runner is new) is ended first, so that the switch
# reaches a fresh one.
Get-Process -Name 'SimplySignDesktop' -ErrorAction SilentlyContinue | ForEach-Object { try { $_.Kill(); [void]$_.WaitForExit(5000) } catch {} }
$code = Get-Totp $env:CERTUM_SIMPLYSIGN_TOTP_SECRET
Write-Host "::add-mask::$code"
Start-Process -FilePath $Exe -ArgumentList @('/autologin', "$env:CERTUM_SIMPLYSIGN_ID".Trim(), $code) | Out-Null
Write-Host 'Login sent to SimplySign Desktop (/autologin), once.'

# 4. The session is open when the certificate (with its key in the cloud) shows up in the user's store.
for ($i = 0; $i -lt 90; $i++) {
    Start-Sleep -Seconds 1
    $certificate = Find-Certificate $env:RELEASE_SIGNER_NAME
    if ($certificate) { Write-Host "SimplySign session open: certificate valid until $($certificate.NotAfter.ToString('yyyy-MM-dd'))."; exit 0 }
}
try { Write-Windows } catch { Write-Host 'The windows of the application could not be listed.' }
$others = @(Get-ChildItem Cert:\CurrentUser\My | Where-Object { $_.HasPrivateKey -and ($_.EnhancedKeyUsageList.ObjectId -contains '1.3.6.1.5.5.7.3.3') }).Count
Write-Host "Code-signing certificates in the user's store under another name: $others"
throw 'the certificate did not appear within 90 s: login refused, switch not understood, or wrong signer name. Not retried.'
