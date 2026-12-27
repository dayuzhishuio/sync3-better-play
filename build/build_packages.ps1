$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$version = (Get-Content -LiteralPath (Join-Path $repoRoot 'VERSION') -Raw).Trim()
$distRoot = Join-Path $repoRoot 'dist'
$runtimeDir = Join-Path $distRoot 'runtime'
$workRoot = Join-Path $PSScriptRoot '_package'
$utf8 = [System.Text.UTF8Encoding]::new($false)

& (Join-Path $PSScriptRoot 'build_runtime.ps1')
if ($LASTEXITCODE -ne 0) { throw 'runtime build failed' }

if (Test-Path -LiteralPath $workRoot) {
    $resolved = (Resolve-Path -LiteralPath $workRoot).Path
    if (-not $resolved.StartsWith(
            $repoRoot + [IO.Path]::DirectorySeparatorChar,
            [StringComparison]::OrdinalIgnoreCase)) {
        throw "unexpected build path: $resolved"
    }
    Remove-Item -LiteralPath $resolved -Recurse -Force
}
New-Item -ItemType Directory -Path $workRoot -Force | Out-Null

function Copy-Tree {
    param([string]$Source, [string]$Destination)
    Copy-Item -LiteralPath $Source -Destination $Destination -Recurse -Force
}

function Write-PayloadHashes {
    param([string]$Stage)
    $hashLines = @(
        ('{0}  fbp/bin/fbp-navd' -f
            (Get-FileHash -LiteralPath (Join-Path $Stage 'files\fbp\bin\fbp-navd') -Algorithm SHA1).Hash.ToLowerInvariant()),
        ('{0}  fbp/lib/libFordBetterPlayHost.so' -f
            (Get-FileHash -LiteralPath (Join-Path $Stage 'files\fbp\lib\libFordBetterPlayHost.so') -Algorithm SHA1).Hash.ToLowerInvariant())
    )
    [IO.File]::WriteAllText(
        (Join-Path $Stage 'files\hashes.txt'),
        (($hashLines -join "`n") + "`n"),
        $utf8
    )
}

$installRoot = Join-Path $workRoot 'install'
$installStage = Join-Path $installRoot 'SyncMyMod'
Copy-Tree (Join-Path $repoRoot 'packaging\install\SyncMyMod') $installStage
New-Item -ItemType Directory -Path `
    (Join-Path $installStage 'files\fbp\bin'), `
    (Join-Path $installStage 'files\fbp\lib') -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $runtimeDir 'fbp-navd') `
    -Destination (Join-Path $installStage 'files\fbp\bin\fbp-navd')
Copy-Item -LiteralPath (Join-Path $runtimeDir 'libFordBetterPlayHost.so') `
    -Destination (Join-Path $installStage 'files\fbp\lib\libFordBetterPlayHost.so')
Write-PayloadHashes $installStage
[IO.File]::WriteAllBytes((Join-Path $installRoot 'DONTINDX.MSA'), [byte[]]@())

$installZip = Join-Path $distRoot "FordBetterPlay-AppleGoogle-V$version.zip"
$uninstallZip = Join-Path $distRoot "FordBetterPlay-AppleGoogle-V$version-Uninstall.zip"
$diagZip = Join-Path $distRoot "FordBetterPlay-AppleGoogle-Diag-$version.zip"
foreach ($path in @($installZip, $uninstallZip, $diagZip)) {
    if (Test-Path -LiteralPath $path) {
        Remove-Item -LiteralPath $path -Force
    }
}
Compress-Archive -LiteralPath @(
    (Join-Path $installRoot 'DONTINDX.MSA'),
    $installStage
) -DestinationPath $installZip -CompressionLevel Optimal

$uninstallRoot = Join-Path $workRoot 'uninstall'
$uninstallStage = Join-Path $uninstallRoot 'SyncMyMod'
Copy-Tree (Join-Path $repoRoot 'packaging\install\SyncMyMod') $uninstallStage
New-Item -ItemType Directory -Path `
    (Join-Path $uninstallStage 'files\fbp\bin'), `
    (Join-Path $uninstallStage 'files\fbp\lib') -Force | Out-Null
Copy-Item -LiteralPath (Join-Path $runtimeDir 'fbp-navd') `
    -Destination (Join-Path $uninstallStage 'files\fbp\bin\fbp-navd')
Copy-Item -LiteralPath (Join-Path $runtimeDir 'libFordBetterPlayHost.so') `
    -Destination (Join-Path $uninstallStage 'files\fbp\lib\libFordBetterPlayHost.so')
Write-PayloadHashes $uninstallStage
$configPath = Join-Path $uninstallStage 'config.sh'
$config = [IO.File]::ReadAllText($configPath)
$config = $config -replace 'ACTION="[^"]*"', 'ACTION="UNINSTALL"'
$config = $config -replace 'PURGE=[01]', 'PURGE=1'
[IO.File]::WriteAllText($configPath, $config, $utf8)
[IO.File]::WriteAllBytes((Join-Path $uninstallRoot 'DONTINDX.MSA'), [byte[]]@())
Compress-Archive -LiteralPath @(
    (Join-Path $uninstallRoot 'DONTINDX.MSA'),
    $uninstallStage
) -DestinationPath $uninstallZip -CompressionLevel Optimal

$diagRoot = Join-Path $workRoot 'diag'
$diagStage = Join-Path $diagRoot 'SyncMyMod'
Copy-Tree (Join-Path $repoRoot 'packaging\diag\SyncMyMod') $diagStage
$diagAuto = Join-Path $diagStage 'autoinstall.sh'
$diagText = [IO.File]::ReadAllText($diagAuto)
$diagText = $diagText -replace 'PACKAGE_VERSION="[^"]*"',
    ('PACKAGE_VERSION="{0}-ag"' -f $version)
[IO.File]::WriteAllText($diagAuto, $diagText, $utf8)
[IO.File]::WriteAllBytes((Join-Path $diagRoot 'DONTINDX.MSA'), [byte[]]@())
Compress-Archive -LiteralPath @(
    (Join-Path $diagRoot 'DONTINDX.MSA'),
    $diagStage
) -DestinationPath $diagZip -CompressionLevel Optimal

foreach ($path in @($installZip, $uninstallZip, $diagZip)) {
    $item = Get-Item -LiteralPath $path
    $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash
    Write-Output ("built {0} ({1} bytes, SHA256 {2})" -f
        $item.FullName, $item.Length, $hash)
}
