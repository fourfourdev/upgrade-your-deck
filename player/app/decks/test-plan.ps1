# Tries the screen cases of the deck windows without any hardware: open, closed, unplugged, other connector, other sizes. Takes a few seconds.
Add-Type -Path "$PSScriptRoot\plan.cs", "$PSScriptRoot\..\guide.cs", "$PSScriptRoot\..\choices.cs" -ReferencedAssemblies System.Web.Extensions
$script:bad = 0
function Is([string]$what, [string]$got, [string]$want) { $ok = $got -eq $want; if (-not $ok) { $script:bad++ }; Write-Host "  [$(if ($ok) { ' OK ' } else { 'FAIL' })] $what -> $got$(if (-not $ok) { ", expected $want" })" -ForegroundColor $(if ($ok) { 'Green' } else { 'Red' }) }
$LAP = '\\?\DISPLAY#LAP0001#4&1&0&UID1#{x}'; $L = '\\?\DISPLAY#HDM0070#5&1&0&UID517#{x}'; $R = '\\?\DISPLAY#HDM0070#5&1&0&UID518#{x}'; $R2 = '\\?\DISPLAY#HDM0070#5&1&0&UID520#{x}'; $TV = '\\?\DISPLAY#TV00001#5&1&0&UID530#{x}'
$size = @{ $LAP = @(1920, 1200); $L = @(1024, 600); $R = @(1024, 600); $R2 = @(1024, 600); $TV = @(3840, 2160) }
$folder = Join-Path ([IO.Path]::GetTempPath()) "uyd-plan-$PID"
# the screens stand side by side in this order, the first one is the main screen
function Spots([string[]]$ids) {
  $at = New-Object 'Collections.Generic.List[int[]]'; $n = New-Object 'Collections.Generic.List[string]'; $x = 0
  foreach ($i in $ids) { $at.Add([int[]]@($x, 0, $size[$i][0], $size[$i][1])); $n.Add($i); $x += $size[$i][0] }
  , [Plan]::Spots($at, $n, $(if ($ids -contains $LAP) { $LAP } else { '' }))
}
function Name([string]$id) { @{ $LAP = 'laptop'; $L = 'L'; $R = 'R'; $R2 = 'R2'; $TV = 'TV' }[$id] }
function Text($p) { (@($p.Decks | Sort-Object Role | ForEach-Object { "$(@('', 'left', 'right', 'both')[$_.Role])=$(Name $_.Id)$(if (-not $_.Full) { ' window' })" }) + $(if ($p.Lost) { "lost $($p.Lost)" }) + $(if ($p.New) { 'new' }) | Where-Object { $_ }) -join ', ' }
function Fresh { Remove-Item $folder -Recurse -Force -ErrorAction SilentlyContinue; $script:c = New-Object Choices $folder; $script:last = New-Object 'Collections.Generic.List[Collections.Generic.Dictionary[string,object]]' }
# the same steps as in decks.cs
function Look([string[]]$ids) { $s = Spots $ids; $c.Look([Collections.Generic.List[string]]$ids, @($s | Where-Object { -not $_.Mine }).Count); $now = New-Object 'Collections.Generic.List[Collections.Generic.Dictionary[string,object]]'; if ($c.Kind) { $now = $c.Now }; $p = [Plan]::For($s, $now, $last); if ($c.Kind) { $c.Use(); $script:last = $c.Now }; Text $p }
function Choose([string[]]$ids, [hashtable]$roles) { $s = Spots $ids; Look $ids | Out-Null; $list = New-Object 'Collections.Generic.List[Collections.Generic.Dictionary[string,object]]'
  foreach ($k in $roles.Keys) { $d = New-Object 'Collections.Generic.Dictionary[string,object]'; $d['role'] = $roles[$k]; $d['id'] = $k; $d['main'] = [Plan]::Find($s, $k).Mine; $list.Add($d) }; $c.Save($list); Look $ids }
function Guess([string[]]$ids) { $g = [Plan]::Guess((Spots $ids)); (@($g.Keys | Sort-Object { $g[$_] } | ForEach-Object { "$(@('', 'left', 'right', 'both')[$g[$_]])=$(Name $_)" })) -join ', ' }
try {
  Is 'guess: laptop and two screens' (Guess $LAP, $L, $R) 'left=L, right=R'; Is 'guess: only the laptop' (Guess @($LAP)) 'both=laptop'; Is 'guess: laptop and one screen' (Guess $LAP, $L) 'both=L'; Is 'guess: closed laptop, two screens' (Guess $L, $R) 'left=L, right=R'; Is 'guess: a TV as well' (Guess $LAP, $TV, $L, $R) 'left=L, right=R'
  Fresh; Is 'first start: ask' (Look $LAP, $L, $R) 'new'
  Is 'chosen with the laptop open' (Choose @($LAP, $L, $R) @{ $L = 1; $R = 2 }) 'left=L, right=R'
  Is 'laptop closed' (Look $L, $R) 'left=L, right=R'; Is 'laptop opened' (Look $LAP, $L, $R) 'left=L, right=R'
  Is 'right screen unplugged' (Look $LAP, $L) 'left=L, lost right'; Is 'plugged in again' (Look $LAP, $L, $R) 'left=L, right=R'
  Is 'unplugged with the laptop closed: stays full screen' (Look @($L)) 'left=L, lost right'; Is 'plugged in again, still closed' (Look $L, $R) 'left=L, right=R'
  Is 'unplugged once more' (Look $LAP, $L) 'left=L, lost right'; Is 'back on another connector' (Look $LAP, $L, $R2) 'left=L, right=R2'
  Is 'back on the old one' (Look $LAP, $L, $R) 'left=L, right=R'; Is 'both unplugged' (Look @($LAP)) 'lost both'; Is 'both back' (Look $LAP, $L, $R) 'left=L, right=R'
  Look $LAP, $L | Out-Null; Is 'one gone, both sides on the other' (Choose @($LAP, $L) @{ $L = 3 }) 'both=L'; Is 'the pair is complete again' (Look $LAP, $L, $R) 'left=L, right=R'; Is 'a TV on top changes nothing' (Look $LAP, $L, $R, $TV) 'left=L, right=R'
  Fresh; Look @($LAP) | Out-Null; Is 'tried on the laptop first' (Choose @($LAP) @{ $LAP = 3 }) 'both=laptop window'; Is 'then two screens are connected' (Look $LAP, $L, $R) 'both=laptop window, new'
  Fresh; Look $L, $R | Out-Null; Is 'closed at the very first start' (Choose @($L, $R) @{ $L = 1; $R = 2 }) 'left=L, right=R'; Is 'opened later' (Look $LAP, $L, $R) 'left=L, right=R'
  Fresh; New-Item -ItemType Directory -Force $folder | Out-Null; $set = [Choices]::Set([Collections.Generic.List[string]]@($LAP, $L, $R)); [IO.File]::WriteAllText("$folder\screens.json", (ConvertTo-Json @{ screens = @(@{ role = 3; id = $L; main = $false }); with = $set } -Depth 4)); Is 'both sides on one of two screens, chosen with Setup.cmd: not asked again' (Look $LAP, $L, $R) 'both=L'
  Is 'window on the laptop' ([Plan]::Window([int[]]@(0, 0, 1920, 1200), 3) -join ',') '192,134,1536,864'
} finally { Remove-Item $folder -Recurse -Force -ErrorAction SilentlyContinue }
if ($script:bad) { Write-Host "`n  $script:bad cases are wrong." -ForegroundColor Red; exit 1 }; Write-Host "`n  All cases are right." -ForegroundColor Green; exit 0
