# Run after benchmarks, to avoid concurrent simulation/rendering load in timings.
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
function Check-Exit([string]$Action) {
    if ($LASTEXITCODE -ne 0) { throw "$Action failed with exit $LASTEXITCODE" }
}
& "$PSScriptRoot/build.ps1" -Debug
& "$root/build/lbm_debug.exe" test | Tee-Object -FilePath "$root/results/validation_debug.txt"
Check-Exit 'Debug validation'
& "$PSScriptRoot/build.ps1" -Serial
& "$root/build/lbm_serial.exe" test | Tee-Object -FilePath "$root/results/validation_serial.txt"
Check-Exit 'Serial validation'
& "$root/build/lbm.exe" bench --n 8 --steps 20 --threads 4 --repeats 1 --dump "$root/results/reference_n8_t20.csv" | Set-Content "$root/results/reference_run.csv"
Check-Exit 'Reference export'
& "$root/build/lbm_serial.exe" bench --n 8 --steps 20 --threads 1 --repeats 1 --dump "$root/results/serial_n8_t20.csv" | Set-Content "$root/results/serial_reference_run.csv"
Check-Exit 'Serial export'
$python = "$root/.venv/Scripts/python.exe"
& $python "$PSScriptRoot/compare.py" "$root/results/reference_n8_t20.csv" "$root/results/serial_n8_t20.csv" --atol 0 --rtol 0 | Tee-Object -FilePath "$root/results/build_comparison.txt"
Check-Exit 'Population comparison'
& "$root/build/lbm.exe" demo --n 48 --steps 300 --threads 4 --interval 10 --out "$root/results/demo" | Tee-Object -FilePath "$root/results/demo_run.txt"
Check-Exit 'Demo'
& $python "$PSScriptRoot/render.py" "$root/results/demo" | Tee-Object -FilePath "$root/results/render_log.txt"
Check-Exit 'Rendering'
& $python "$PSScriptRoot/audit_outputs.py" | Tee-Object -FilePath "$root/results/output_audit.txt"
Check-Exit 'Output audit'
& $python "$PSScriptRoot/report.py"
Check-Exit 'Report'
& $python -m pip freeze | Set-Content "$root/results/plotting_environment.txt"
Check-Exit 'Dependency record'
Write-Output 'All build, comparison, demo and rendering checks passed.'
