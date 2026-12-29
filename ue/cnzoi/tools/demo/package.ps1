# Builds the downloadable Windows demo into Saved/Demo/Package and zips it. Neither goes to git.
#
#   powershell -ExecutionPolicy Bypass -File tools\demo\package.ps1            # build, cook, stage, zip
#   powershell -ExecutionPolicy Bypass -File tools\demo\package.ps1 -SkipCook  # code only
#
# Only the Victoria district map, what it references and the folders loaded by path are cooked.
param(
    [string]$Engine = 'E:\UE\UE_5.9',
    [int]$Jobs = 4,
    [switch]$SkipBuild,
    [switch]$SkipCook,
    [switch]$SkipZip
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$out = "$root\Saved\Demo\Package"
$zip = "$root\Saved\Demo\PCSP-Demo-Win64.zip"
$map = '/Game/PCSP/Maps/Map_PCSPDistrict_Portfolio_Visual'

$free = (Get-PSDrive $root.Substring(0, 1)).Free / 1GB
if (-not $SkipCook -and $free -lt 12) { throw "Only $([math]::Round($free, 1)) GB free on the project's drive; cooking needs about 12." }

# The cooker loads the project's Blueprints through the editor modules. Stale ones produce a
# package that crashes on start, so they are always brought up to date first.
if (-not $SkipCook) {
    & "$Engine\Engine\Build\BatchFiles\Build.bat" cnzoiEditor Win64 Development "-project=$root\cnzoi.uproject" -waitmutex -NoUBA "-MaxParallelActions=$Jobs"
    if ($LASTEXITCODE) { throw "Editor build failed ($LASTEXITCODE)" }
}

$uat = "$Engine\Engine\Build\BatchFiles\RunUAT.bat"
$run = @('BuildCookRun', "-project=$root\cnzoi.uproject", '-target=PCSPDemo', '-platform=Win64', '-clientconfig=Shipping',
    '-installed', '-nocompileeditor', '-nop4', '-utf8output', '-unattended', "-map=$map")

# Two calls: UAT gives the cooker this folder as it is, but looks for <folder>\Windows when staging.
if (-not $SkipCook) {
    # Editor automation plugins stay out of the cooker too, otherwise their content is cooked.
    # GameFeatures normally comes with them and DefaultGame.ini names one of its classes.
    & $uat @run -cook -skipstage "-CookOutputDir=$root\Saved\Demo\Cooked\Windows" `
        '-AdditionalCookerOptions=-DisablePlugins=AIAssistant,AllToolsets,ModelContextProtocol,RemoteControlComponents -EnablePlugins=GameFeatures'
    if ($LASTEXITCODE) { throw "Cook failed ($LASTEXITCODE)" }
}

$run += if ($SkipBuild) { '-skipbuild' } else { '-build', "-ubtargs=-NoHotReloadFromIDE -NoUBA -MaxParallelActions=$Jobs" }
& $uat @run -skipcook "-CookOutputDir=$root\Saved\Demo\Cooked" -stage "-stagingdirectory=$out" -pak -iostore -compressed `
    -nodebuginfo -prereqs "-applocaldirectory=$Engine\Engine\Binaries\ThirdParty\AppLocalDependencies"
if ($LASTEXITCODE) { throw "Staging failed ($LASTEXITCODE)" }

Copy-Item "$PSScriptRoot\PLAY.txt" "$out\Windows\README.txt"
$size = (Get-ChildItem "$out\Windows" -Recurse -File | Measure-Object Length -Sum).Sum
"Folder: {0:n0} MB" -f ($size / 1MB)
if (-not $SkipZip) {
    if (Test-Path $zip) { Remove-Item $zip }
    & "$env:SystemRoot\System32\tar.exe" -a -c -f $zip -C $out --exclude '*/Saved' --exclude 'Manifest_*.txt' Windows
    if ($LASTEXITCODE) { throw "zip failed ($LASTEXITCODE)" }
    "Zip: {0:n0} MB, {1}" -f ((Get-Item $zip).Length / 1MB), $zip
}
