# Checks what is needed, starts the player and opens the deck screens. On the first start it asks which screen shows what.
#   -Check        only check, start nothing
#   -Setup        ask again which screen shows what (same as Setup.cmd)
#   -Swap         swap the left and right decks (remembered)
#   -NoWindows    only the player, no screens
#   -Stick E:     drive of the rekordbox USB stick, otherwise it is searched
#   -SaveCuesToStick on|off   write hot cues you set or delete to the stick (remembered). Off unless you switch it on.
param([switch]$Check, [switch]$Setup, [switch]$Swap, [switch]$NoWindows, [string]$Stick = '', [ValidateSet('on', 'off')][string]$SaveCuesToStick, [int]$Port = 8790)
$dir = $PSScriptRoot; $data = "$dir\data"; $url = "http://127.0.0.1:$Port"
. "$dir\windows.ps1"
. "$dir\setup.ps1"
$script:stop = 0
function Ok([string]$t) { Write-Host '  [ OK ] ' -ForegroundColor Green -NoNewline; Write-Host $t }
function Warn([string]$t, [string]$fix) { Write-Host '  [NOTE] ' -ForegroundColor Yellow -NoNewline; Write-Host $t; if ($fix) { Write-Host "         $fix" -ForegroundColor DarkGray } }
function Fail([string]$t, [string]$fix) { $script:stop++; Write-Host '  [STOP] ' -ForegroundColor Red -NoNewline; Write-Host $t; if ($fix) { Write-Host "         $fix" -ForegroundColor DarkGray } }
function Leave([int]$code) { if (-not $Check) { Write-Host; Read-Host '  Press Enter to close' | Out-Null }; exit $code }

Write-Host "`n  DDJ-1000 player (beta)`n"
$running = $false; try { Invoke-RestMethod "$url/status" -TimeoutSec 1 | Out-Null; $running = $true } catch {}
$exe = @("$dir\player.exe", "$dir\build\Release\player.exe") | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($exe) { Ok 'player.exe' } else { Fail 'player.exe is missing.' 'Unpack the whole ZIP first. In the source folder, run build.ps1.' }

if ($running) { Ok 'The player is already running' }
else {
  if (Get-Process rekordbox -ErrorAction SilentlyContinue) { Fail 'rekordbox is open.' 'Close it. Only one program can use the controller at a time.' } else { Ok 'rekordbox is closed' }
  # controllers\*.txt says which controllers are known. The player reads the files itself, here only the names are needed.
  $known = @(foreach ($f in Get-ChildItem "$dir\controllers\*.txt" -ErrorAction SilentlyContinue | Where-Object { $_.Name -notlike '_*' }) {
    $v = @{}; foreach ($l in Get-Content -LiteralPath $f.FullName -Encoding UTF8) { if ($l -match '^\s*(name|midi|audio)\s*=\s*(.+?)\s*(\s#.*)?$') { $v[$Matches[1]] = $Matches[2] } }
    if ($v.name -and $v.midi -and $v.audio) { [pscustomobject]$v }
  })
  $names = @($known | ForEach-Object { $_.name }) -join ', '
  $dev = $known | Sort-Object { $_.midi.Length } -Descending | Where-Object { Get-CimInstance Win32_PnPEntity -Filter "Name LIKE '%$($_.midi -replace "[%_'\[\\]", '_')%'" | Where-Object { $_.Present } } | Select-Object -First 1
  if (-not $known) { Fail 'No controller file found.' 'Unpack the whole ZIP first. The files are in the folder controllers.' }
  elseif ($dev) { Ok "$($dev.name) is connected" } else { Fail "$names not found." 'Connect it by USB, switch it on and wait a few seconds.' }
  if (-not $dev) { $dev = $known | Select-Object -First 1 }
  if ($dev) {
    if (Get-ChildItem 'HKLM:\SOFTWARE\ASIO' -ErrorAction SilentlyContinue | Where-Object { $_.PSChildName.Contains($dev.audio) }) { Ok "$($dev.name) audio driver (ASIO)" } else { Fail "The $($dev.name) audio driver (ASIO) is not installed." 'Get it from the support page of the manufacturer, then restart Windows.' }
  }
}
$chrome = @("$env:ProgramFiles\Google\Chrome\Application\chrome.exe", "${env:ProgramFiles(x86)}\Google\Chrome\Application\chrome.exe", "$env:LOCALAPPDATA\Google\Chrome\Application\chrome.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $NoWindows) { if ($chrome) { Ok 'Google Chrome' } else { Fail 'Google Chrome is missing. It shows the deck screens.' 'Install it from https://www.google.com/chrome/' } }
$drives = if ($Stick) { @($Stick.TrimEnd('\')) } else { @([IO.DriveInfo]::GetDrives() | Where-Object { $_.IsReady -and $_.DriveType -ne 'CDRom' -and $_.Name -notlike 'C:*' } | ForEach-Object { $_.Name.TrimEnd('\') }) }
$found = $drives | Where-Object { Test-Path -LiteralPath "$_\PIONEER\rekordbox\export.pdb" } | Select-Object -First 1
if ($found) { Ok "USB stick with a rekordbox export ($found)" } else { Warn 'No USB stick with a rekordbox export found.' 'Export your playlists to a stick in rekordbox. You can plug it in later, the player keeps looking.' }
$all = [Screens]::All(); $file = "$data\screens.json"; $role = Read-Screens $file $all
if (-not $NoWindows) { if ($null -ne $role -and -not $Setup) { Ok "Screens: $(Get-ScreenText $all $role)" } elseif ($Check) { Warn "$($all.Count) screen$(if ($all.Count -gt 1) { 's' }) found." 'The first start asks which one shows what.' } }
$cues = "$data\save-cues-to-stick.txt"
$before = (Test-Path -LiteralPath $cues) -and "$(Get-Content -LiteralPath $cues -TotalCount 1)".Trim() -eq 'on'
$save = if ($SaveCuesToStick) { $SaveCuesToStick -eq 'on' } else { $before }
if ($save) { Warn 'Saving hot cues to the stick is ON.' 'The originals are kept in data\stick-backup. To switch it off: Start.cmd -SaveCuesToStick off' }
else { Ok 'Hot cues stay on this computer, the stick is not changed' }
if ($running -and $save -ne $before) { Warn 'This change needs a restart of the player.' 'Run Stop.cmd, then Start.cmd.' }
if ($script:stop) { Write-Host "`n  Not started. Please fix the point$(if ($script:stop -gt 1) { 's' }) marked STOP and start again." -ForegroundColor Yellow; Leave 1 }
if ($Check) { Write-Host "`n  Ready to start." -ForegroundColor Green; exit 0 }

New-Item -ItemType Directory -Force $data | Out-Null
if (-not $NoWindows -and $null -ne $role -and "$((Read-ScreenFile $file).with)" -ne (Get-ScreenSet)) {      # other screens than last time, for example the laptop is closed
  Restore-Turns $file; Start-Sleep -Milliseconds 500; $all = [Screens]::All(); $role = Read-Screens $file $all
}
if ($SaveCuesToStick) { Set-Content -LiteralPath $cues $SaveCuesToStick.ToLower() -Encoding ascii }
if (-not $NoWindows) {
  $old = "$data\monitors-swapped.txt"      # from the first beta
  $ask = $Setup -or $null -eq $role
  if ($null -eq $role) { $role = Get-ScreenGuess $all; if (Test-Path -LiteralPath $old) { $Swap = $true; $ask = $Setup; Remove-Item -LiteralPath $old } }
  if ($Swap) { [SetupForm]::Swap($role) }
  if ($ask) {
    Write-Host "`n  Choose your screens in the window that just opened." -ForegroundColor Cyan
    if (-not [SetupForm]::Ask($all, $role)) { Write-Host "`n  Cancelled, nothing was changed.`n"; Start-Sleep -Seconds 1; exit 0 }
    if ($Setup) { Remove-Item -LiteralPath $file -ErrorAction SilentlyContinue }
  }
  Save-Screens $file $all $role
}
if (-not $running) {
  $a = @('--port', $Port, '--data', "`"$data`"", '--web', "`"$dir\web`""); if ($Stick) { $a += '--stick', $Stick }
  Start-Process -WindowStyle Hidden $exe -ArgumentList $a
}
if (-not $NoWindows) {
  Stop-DeckWindows $url
  $put = @(); $ids = [Screens]::Ids()
  for ($i = 0; $i -lt $all.Count; $i++) {
    if (-not $role[$i]) { continue }
    $d = @('', '1', '2', 'both')[$role[$i]]; $b = $all[$i]; $full = -not (Test-Window $file $all $i)
    if (-not $full) {      # the main screen stays usable: a window in the middle, F11 makes it full screen
      $w = [int][Math]::Min($b[2] * 0.8, $b[3] * 0.8 * 16 / 9); $h9 = [int]($w * $(if ($d -eq 'both') { 9 / 16 } else { 600 / 1024 }))
      $b = [int[]]@([int](($b[2] - $w) / 2), [int](($b[3] - $h9) / 2.5), $w, $h9)
    }
    $c = "--user-data-dir=`"$data\chrome\deck$d`"", '--no-first-run', '--no-default-browser-check', '--disable-features=Translate', "--window-position=$($b[0]),$($b[1])", "--window-size=$($b[2]),$($b[3])"
    if ($full) { $c += '--kiosk' }
    Start-Process $chrome -ArgumentList ($c + "--app=$url/?deck=$d")
    $put += @{ d = $d; b = $b; full = $full; id = $ids[$i]; name = Get-ScreenText @(, $all[$i]) @(, $role[$i]); good = 0 }
  }
  # Chrome sometimes moves a full screen window once more after it opened, so every window has to stay in place for a while
  for ($t = 0; $t -lt 24 -and @($put | Where-Object { $_.good -lt 3 }); $t++) {
    Start-Sleep -Milliseconds 500
    $open = @(Get-DeckWindow $url '')
    foreach ($x in $put) {
      $p = $open | Where-Object { $_.CommandLine.Contains("?deck=$($x.d)") } | Select-Object -First 1; $h = [IntPtr]::Zero
      if ($p) { $h = [Screens]::Find([uint32]$p.ProcessId) }
      if ($h -eq [IntPtr]::Zero) { continue }
      if ([Screens]::At($h, $x.b)) { $x.good++ } else { $x.good = 0; [Screens]::Place($h, $x.b, $x.full) | Out-Null }
    }
  }
  foreach ($x in $put) { if ($x.good -lt 3) { Warn "The window for the $($x.name -replace ' on screen.*') is not in the right place." 'Run Stop.cmd and start again.' } }
  # Closing the laptop moves the windows. This one runs hidden next to the player and puts them back
  $keep = @($put | Where-Object { $_.full -and $_.id } | ForEach-Object { @{ d = $_.d; id = $_.id } })
  ConvertTo-Json @{ run = [guid]::NewGuid().ToString(); windows = $keep } -Depth 4 | Set-Content -LiteralPath "$data\windows.json" -Encoding ascii
  if ($keep) { Start-Process -WindowStyle Hidden powershell -ArgumentList '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "`"$dir\keep-screens.ps1`"", '-Port', $Port }
  if (-not [SetupForm]::Any($role)) { Write-Host "`n  Open $url/?deck=both in a browser, or ?deck=1 and ?deck=2." -ForegroundColor Cyan }
}
for ($t = 0; $t -lt 24; $t++) { try { $s = Invoke-RestMethod "$url/status" -TimeoutSec 1; if ($s.ddj -and $s.blocks -gt 0) { break } } catch {}; Start-Sleep -Milliseconds 500 }
$log = @(Get-Content -LiteralPath "$data\player.log" -Tail 60 -Encoding UTF8 -ErrorAction SilentlyContinue)      # what this controller does not have
for ($i = $log.Count - 1; $i -ge 0 -and $log[$i] -notlike '*  Player started*'; $i--) { if ($log[$i] -match '^\S+ \S+  (.* (runs without: |still needs ).*)$') { Write-Host; Warn $Matches[1] } }
if ($s.ddj -and $s.blocks -gt 0) { Write-Host "`n  The player is running. Use Stop.cmd to quit, Setup.cmd to change the screens.`n" -ForegroundColor Green; Start-Sleep -Seconds 3; exit 0 }
Write-Host "`n  The player has no sound yet. Last messages (data\player.log):`n" -ForegroundColor Yellow
Get-Content -LiteralPath "$data\player.log" -Tail 4 -Encoding UTF8 -ErrorAction SilentlyContinue
Leave 1
