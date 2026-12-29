# Builds the trial of the deck windows without Chrome: dist\deck-windows, ready to start with a double click.
# Needs player.exe (build.ps1) and Python for the demo stick (tests\make_stick.py). Nothing is installed.
param([string]$Exe = "$PSScriptRoot\..\..\build\Release\player.exe", [string]$Out = "$PSScriptRoot\..\..\dist\deck-windows")
$ErrorActionPreference = 'Stop'; $dir = (Resolve-Path "$PSScriptRoot\..\..").Path; $Out = [IO.Path]::GetFullPath($Out)
if (-not (Test-Path $Exe)) { Write-Host '  player.exe is missing. Run build.ps1 first.' -ForegroundColor Yellow; exit 1 }
& "$PSScriptRoot\test-plan.ps1" | Select-String 'FAIL|All cases' | ForEach-Object { Write-Host $_ }; if ($LASTEXITCODE) { exit 1 }
New-Item -ItemType Directory -Force "$Out\web", "$Out\app\ui\fonts", "$Out\app\decks", "$Out\controllers" | Out-Null
Copy-Item $Exe "$Out\player.exe" -Force; Copy-Item "$dir\VERSION" $Out -Force
foreach ($f in 'index.html', 'kern.js', 'library.js', 'live.js', 'ui.css', 'library.css') { Copy-Item "$dir\web\$f" "$Out\web" -Force }; Copy-Item "$dir\controllers\*.txt" "$Out\controllers" -Force
Copy-Item "$dir\app\ui\look.css" "$Out\app\ui" -Force; Copy-Item "$dir\app\ui\fonts\*" "$Out\app\ui\fonts" -Force
foreach ($f in 'menu.js', 'panel.html', 'panel.css', 'panel.js') { Copy-Item "$PSScriptRoot\$f" "$Out\app\decks" -Force }
Copy-Item "$dir\third_party\webview2\*.dll" $Out -Force
& "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ /warnaserror+ "/out:$Out\Deck Screens.exe" "/win32icon:$dir\app\icon.ico" "/win32manifest:$dir\app\app.manifest" /r:System.Management.dll /r:System.Windows.Forms.dll /r:System.Drawing.dll /r:System.Web.Extensions.dll "/r:$Out\Microsoft.Web.WebView2.Core.dll" "$PSScriptRoot\decks.cs" "$PSScriptRoot\plan.cs" "$dir\app\guide.cs" "$dir\app\choices.cs" "$dir\app\checks.cs" "$dir\app\screens.cs"
if ($LASTEXITCODE) { exit 1 }
if (-not (Test-Path "$Out\demo-stick\PIONEER")) { & python "$dir\tests\make_stick.py" "$Out\demo-stick" 600 2 Demo; if ($LASTEXITCODE) { exit 1 } }
Write-Host "  $Out\Deck Screens.exe" -ForegroundColor Green
