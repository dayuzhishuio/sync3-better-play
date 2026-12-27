$ErrorActionPreference = 'Stop'

$gcc = Get-Command gcc -ErrorAction SilentlyContinue
if ($null -eq $gcc) {
    throw 'gcc was not found on PATH'
}

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$srcRoot = Join-Path $repoRoot 'src'
$buildRoot = Join-Path $PSScriptRoot '_build'
New-Item -ItemType Directory -Path $buildRoot -Force | Out-Null
$binary = Join-Path $buildRoot 'test_fbp_apple.exe'

try {
    & $gcc.Source -std=c11 -Wall -Wextra -Werror `
        -I (Join-Path $srcRoot 'protocol') `
        -I (Join-Path $srcRoot 'pps') `
        (Join-Path $srcRoot 'protocol\fbp_wire.c') `
        (Join-Path $srcRoot 'protocol\fbp_core.c') `
        (Join-Path $srcRoot 'pps\fbp_pps.c') `
        (Join-Path $srcRoot 'pps\fbp_apple.c') `
        (Join-Path $PSScriptRoot 'test_fbp_apple.c') `
        -o $binary
    if ($LASTEXITCODE -ne 0) {
        throw "gcc failed with exit code $LASTEXITCODE"
    }
    & $binary
    if ($LASTEXITCODE -ne 0) {
        throw "tests failed with exit code $LASTEXITCODE"
    }
    Write-Output 'Apple/Google maneuver cache tests: PASS'
}
finally {
    if (Test-Path -LiteralPath $binary) {
        Remove-Item -LiteralPath $binary -Force
    }
}
