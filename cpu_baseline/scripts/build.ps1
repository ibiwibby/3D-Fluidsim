param([switch]$Debug, [switch]$Serial)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
New-Item -ItemType Directory -Force "$root/build" | Out-Null
$flags = @('-std=c++17', '-Wall', '-Wextra', '-Wpedantic')
if ($Debug) { $flags += @('-O0', '-g', '-D_GLIBCXX_ASSERTIONS'); $name = 'lbm_debug.exe' }
else { $flags += @('-O3', '-march=native'); $name = 'lbm.exe' }
if (!$Serial) { $flags += '-fopenmp' } else { $name = 'lbm_serial.exe' }
& g++ @flags "$root/src/main.cpp" -o "$root/build/$name"
if ($LASTEXITCODE -ne 0) { throw 'Compilation failed' }
Write-Output "Built $root/build/$name with $($flags -join ' ')"
