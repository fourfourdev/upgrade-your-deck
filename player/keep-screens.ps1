# Keeps the deck windows on their screens and the screens the right way up, also after the laptop was closed or a screen was plugged in again. Started hidden by start.ps1, ends with the player.
param([int]$Port = 8790, [string]$Data = "$PSScriptRoot\data")
. "$PSScriptRoot\windows.ps1"
$url = "http://127.0.0.1:$Port"; $file = "$Data\windows.json"; $saved = "$Data\screens.json"
$first = Get-Content -LiteralPath $file -Raw | ConvertFrom-Json
$win = @($first.windows | ForEach-Object { @{ d = $_.d; id = $_.id; h = [IntPtr]::Zero; look = 0 } })
$before = ''; $set = ''; $hold = 0; $last = Get-Date; $gone = 0; $n = 0
while ($true) {
  Start-Sleep -Milliseconds 700; $n++
  if ($n % 7 -eq 0) {
    try { Invoke-RestMethod "$url/status" -TimeoutSec 2 | Out-Null; $gone = 0 } catch { if (++$gone -ge 4) { exit } }
    try { if ((Get-Content -LiteralPath $file -Raw -ErrorAction Stop | ConvertFrom-Json).run -ne $first.run) { exit } } catch {}      # a newer start has taken over
  }
  if (((Get-Date) - $last).TotalSeconds -gt 8) { $set = '' }; $last = Get-Date      # the laptop was asleep
  $all = [Screens]::All(); $ids = [Screens]::Ids(); if ($all.Count -ne $ids.Count) { continue }
  $now = @(for ($i = 0; $i -lt $all.Count; $i++) { "$($ids[$i]) $($all[$i] -join ',')" }) -join '|'
  if ($now -ne $before) { $before = $now; continue }      # Windows is still arranging the screens
  $s = Get-ScreenSet; if ($s -ne $set) { $set = $s; $hold = $n + 15 }
  if ($n -lt $hold) { Restore-Turns $saved } elseif ($n % 3 -eq 0) { Update-Turns $saved }      # for ten seconds after a change it was Windows, later it was a person
  foreach ($x in $win) {
    $i = $ids.IndexOf([string]$x.id); if ($i -lt 0) { continue }
    if (-not [Screens]::IsWindow($x.h)) {
      if ($n -lt $x.look) { continue }; $x.look = $n + 7; $x.h = [IntPtr]::Zero
      $p = Get-DeckWindow $url $x.d | Select-Object -First 1; if ($p) { $x.h = [Screens]::Find([uint32]$p.ProcessId) }
      if ($x.h -eq [IntPtr]::Zero) { continue }
    }
    if (-not [Screens]::At($x.h, $all[$i]) -or [Screens]::Taskbar($all[$i])) { [Screens]::Place($x.h, $all[$i], $true) | Out-Null }
  }
}
