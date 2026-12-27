$ErrorActionPreference = 'Stop'

$repoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$srcRoot = Join-Path $repoRoot 'src'
$protocol = Join-Path $srcRoot 'protocol'
$pps = Join-Path $srcRoot 'pps'
$outputDir = Join-Path $srcRoot 'output'
$runtime = Join-Path $srcRoot 'runtime'
$buildRoot = Join-Path $PSScriptRoot '_runtime'
$distRoot = Join-Path $repoRoot 'dist\runtime'
$cc = (Get-Command arm-none-eabi-gcc).Source
$readelf = (Get-Command arm-none-eabi-readelf).Source
$senderTag = '7a1f4c8e2d9046b3a5f1e7c9d0b2468a'

foreach ($path in @($buildRoot, $distRoot)) {
    if (Test-Path -LiteralPath $path) {
        $resolved = (Resolve-Path -LiteralPath $path).Path
        if (-not $resolved.StartsWith(
                $repoRoot + [IO.Path]::DirectorySeparatorChar,
                [StringComparison]::OrdinalIgnoreCase)) {
            throw "unexpected build path: $resolved"
        }
        Remove-Item -LiteralPath $resolved -Recurse -Force
    }
}
New-Item -ItemType Directory -Path $buildRoot, $distRoot -Force | Out-Null

$cflags = @(
    '-std=c11',
    '-mcpu=cortex-a9',
    '-marm',
    '-mfloat-abi=soft',
    '-fno-short-enums',
    '-O2',
    '-fno-builtin',
    '-fno-stack-protector',
    '-fno-unwind-tables',
    '-fno-asynchronous-unwind-tables',
    '-ffunction-sections',
    '-fdata-sections',
    "-I$protocol",
    "-I$pps",
    "-I$outputDir"
)

& $cc -shared -nostdlib -fPIC -O2 `
    '-Wl,-soname,libc.so.3' `
    -o (Join-Path $buildRoot 'libc.so.3') `
    (Join-Path $runtime 'libc_stub.c')
if ($LASTEXITCODE -ne 0) { throw 'libc stub build failed' }

& $cc -shared -nostdlib -fPIC -O2 `
    '-Wl,-soname,libNS_FrameworkUnified.so' `
    -o (Join-Path $buildRoot 'libNS_FrameworkUnified.so') `
    (Join-Path $runtime 'ns_stub.c')
if ($LASTEXITCODE -ne 0) { throw 'NS stub build failed' }

& $cc -shared -nostdlib -fPIC -O2 `
    '-Wl,-soname,libFordBetterPlayHost.so' `
    '-Wl,--no-as-needed' `
    -o (Join-Path $buildRoot 'libFordBetterPlayHost.so') `
    (Join-Path $runtime 'host_shim.c') `
    (Join-Path $buildRoot 'libNS_FrameworkUnified.so')
if ($LASTEXITCODE -ne 0) { throw 'host shim build failed' }

$sources = @(
    (Join-Path $runtime 'start.S'),
    (Join-Path $runtime 'fbp_navd.c'),
    (Join-Path $runtime 'pas_host_stub.c'),
    (Join-Path $protocol 'fbp_wire.c'),
    (Join-Path $protocol 'fbp_core.c'),
    (Join-Path $outputDir 'fbp_ford.c'),
    (Join-Path $pps 'fbp_pps.c'),
    (Join-Path $pps 'fbp_apple.c')
)
$objects = @()
foreach ($source in $sources) {
    $name = [IO.Path]::GetFileNameWithoutExtension($source)
    $object = Join-Path $buildRoot "$name.o"
    & $cc @cflags -c -o $object $source
    if ($LASTEXITCODE -ne 0) { throw "object build failed: $source" }
    $objects += $object
}

$navd = Join-Path $distRoot 'fbp-navd'
& $cc -nostdlib -nostartfiles -no-pie `
    -mcpu=cortex-a9 -marm -mfloat-abi=soft -fno-short-enums `
    '-Wl,-e,_start' `
    "-Wl,-T,$(Join-Path $runtime 'link.ld')" `
    '-Wl,--hash-style=sysv' `
    '-Wl,--dynamic-linker=/usr/lib/ldqnx.so.2' `
    "-Wl,--dynamic-list=$(Join-Path $runtime 'pas_exports.txt')" `
    '-Wl,--gc-sections' `
    '-Wl,--allow-shlib-undefined' `
    '-Wl,--no-as-needed' `
    -o $navd `
    @objects `
    (Join-Path $buildRoot 'libFordBetterPlayHost.so') `
    (Join-Path $buildRoot 'libc.so.3')
if ($LASTEXITCODE -ne 0) { throw 'runtime link failed' }

$bytes = [IO.File]::ReadAllBytes($navd)
[byte[]]$qnxAbi = 2, 0, 0, 5
for ($i = 0; $i -lt $qnxAbi.Length; $i++) {
    $bytes[36 + $i] = $qnxAbi[$i]
}
[IO.File]::WriteAllBytes($navd, $bytes)
Copy-Item -LiteralPath (Join-Path $buildRoot 'libFordBetterPlayHost.so') `
    -Destination (Join-Path $distRoot 'libFordBetterPlayHost.so')

$readelfText = & $readelf --wide -h -l -d -A -s $navd 2>&1
if ($LASTEXITCODE -ne 0) { throw 'runtime readelf failed' }
if (-not ($readelfText -match 'Requesting program interpreter: /usr/lib/ldqnx\.so\.2')) {
    throw 'QNX interpreter missing'
}
foreach ($symbol in @(
        'fbp_apple_cache_ingest',
        'fbp_apple_select_current',
        'fbp_apple_render_maneuver',
        'fbp_ford_output_tick')) {
    if (-not ($readelfText -match "GLOBAL\s+DEFAULT\s+[0-9]+\s+$symbol")) {
        throw "required runtime symbol missing: $symbol"
    }
}
if ($readelfText -match '__aeabi_|__gnu_|process_exit') {
    throw 'unexpected compiler/runtime helper symbol'
}

$binaryText = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($navd))
foreach ($required in @(
        'fbp-navd started profile=apple-google',
        'Apple cache hit index=',
        $senderTag)) {
    if ($binaryText.IndexOf($required) -lt 0) {
        throw "required runtime marker missing: $required"
    }
}

$item = Get-Item -LiteralPath $navd
$hash = (Get-FileHash -LiteralPath $navd -Algorithm SHA256).Hash
Write-Output ("built {0} ({1} bytes, SHA256 {2})" -f
    $item.FullName, $item.Length, $hash)
