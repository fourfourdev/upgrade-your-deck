# Packs player.exe with everything it needs into dist\ddj1000-player-VERSION.zip. Personal data never goes in.
param([string]$Version = (Get-Content -LiteralPath "$PSScriptRoot\VERSION" -TotalCount 1).Trim(), [string]$Exe = "$PSScriptRoot\build\Release\player.exe", [string]$Out = "$PSScriptRoot\dist")
$ErrorActionPreference = 'Stop'; $Out = [IO.Path]::GetFullPath($Out); $dir = $PSScriptRoot; $name = "ddj1000-player-$Version"
if (-not (Test-Path $Exe)) { Write-Host '  player.exe is missing. Run build.ps1 first.' -ForegroundColor Yellow; exit 1 }
$tmp = Join-Path $Out $name; $zip = "$tmp.zip"
if (Test-Path $tmp) { Remove-Item $tmp -Recurse -Force }; if (Test-Path $zip) { Remove-Item $zip -Force }
New-Item -ItemType Directory -Force "$tmp\web", "$tmp\app", "$tmp\docs", "$tmp\controllers", "$tmp\diagnose", "$tmp\licenses" | Out-Null
Copy-Item $Exe "$tmp\player.exe"
Copy-Item "$dir\Start.cmd", "$dir\Stop.cmd", "$dir\Setup.cmd", "$dir\Diagnose.cmd", "$dir\start.ps1", "$dir\setup.ps1", "$dir\stop.ps1", "$dir\windows.ps1", "$dir\keep-screens.ps1", "$dir\README.md", "$dir\LICENSE", "$dir\VERSION" $tmp
Copy-Item "$dir\app\checks.cs", "$dir\app\screens.cs" "$tmp\app"
foreach ($f in 'index.html', 'kern.js', 'library.js', 'live.js', 'ui.css', 'library.css') { Copy-Item "$dir\web\$f" "$tmp\web" }
Copy-Item "$dir\docs\*.md" "$tmp\docs"
foreach ($f in 'ddj-1000.txt', 'ddj-flx10.txt', '_template.txt') { Copy-Item "$dir\controllers\$f" "$tmp\controllers" }
Copy-Item "$dir\diagnose\steps.txt" "$tmp\diagnose"
Copy-Item "$dir\third_party\miniaudio-LICENSE" "$tmp\licenses\miniaudio.txt"
Copy-Item "$dir\third_party\asiosdk\LICENSE.txt" "$tmp\licenses\asio-sdk.txt"
foreach ($f in 'stretch', 'linear') { Copy-Item "$dir\third_party\signalsmith\LICENSE-$f.txt" "$tmp\licenses\signalsmith-$f.txt" }
# Compress-Archive in Windows PowerShell writes backslashes, which some programs cannot unpack
Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
$z = [IO.Compression.ZipFile]::Open($zip, 'Create')
try { foreach ($f in Get-ChildItem $tmp -Recurse -File) { [IO.Compression.ZipFileExtensions]::CreateEntryFromFile($z, $f.FullName, $f.FullName.Substring($Out.TrimEnd('\').Length + 1).Replace('\', '/')) | Out-Null } } finally { $z.Dispose() }
Write-Host "  $zip  ($([Math]::Round((Get-Item $zip).Length / 1KB)) KB)" -ForegroundColor Green
