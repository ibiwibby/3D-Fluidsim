param(
    [int[]]$Sizes = @(32,64,96,128),
    [int[]]$Threads = @(1,4,8,14,20),
    [int]$Steps = 60,
    [int]$Repeats = 5,
    [string]$Label = 'benchmark'
)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$result = Join-Path $root "results/$Label"
New-Item -ItemType Directory -Force $result | Out-Null
$env:OMP_DYNAMIC = 'FALSE'
$env:OMP_PROC_BIND = 'TRUE'
$env:OMP_PLACES = 'cores'
$cpu = Get-CimInstance Win32_Processor | Select-Object Name,NumberOfCores,NumberOfLogicalProcessors
$machine = Get-CimInstance Win32_ComputerSystem | Select-Object TotalPhysicalMemory
$os = Get-CimInstance Win32_OperatingSystem | Select-Object Caption,Version
@{
    timestamp_utc = [DateTime]::UtcNow.ToString('o'); cpu = $cpu; memory = $machine; os = $os
    compiler = (& g++ --version | Select-Object -First 1)
    flags = '-std=c++17 -O3 -march=native -fopenmp (no fast-math)'
    source_sha256 = @((Get-FileHash "$root/src/lbm.hpp"),(Get-FileHash "$root/src/main.cpp"))
    executable_sha256 = (Get-FileHash "$root/build/lbm.exe").Hash
    omp_dynamic = $env:OMP_DYNAMIC; omp_proc_bind = $env:OMP_PROC_BIND; omp_places = $env:OMP_PLACES
    steps = $Steps; warmup = 10; repeats = $Repeats; sizes = $Sizes; threads = $Threads
} | ConvertTo-Json -Depth 5 | Set-Content "$result/environment.json"
$rows = @()
foreach ($n in $Sizes) {
    foreach ($nt in $Threads) {
        Write-Output "Benchmark N=$n threads=$nt steps=$Steps repeats=$Repeats"
        $csv = & "$root/build/lbm.exe" bench --n $n --steps $Steps --threads $nt --repeats $Repeats --warmup 10
        if ($LASTEXITCODE -ne 0) { throw "Benchmark failed N=$n threads=$nt" }
        $csv | Set-Content "$result/n${n}_t${nt}.csv"
        $rows += $csv | ConvertFrom-Csv
    }
}
$rows | Export-Csv -NoTypeInformation "$result/raw.csv"
$summary = foreach ($group in ($rows | Group-Object n,threads)) {
    $data = $group.Group
    $times = @($data | ForEach-Object { [double]::Parse($_.seconds,[cultureinfo]::InvariantCulture) } | Sort-Object)
    $middle = [int][Math]::Floor($times.Count/2)
    $median = $times[$middle]
    if ($times.Count % 2 -eq 0) { $median = ($times[$middle-1]+$times[$middle])/2 }
    $n = [int]$data[0].n
    [pscustomobject]@{ n=$n; threads=[int]$data[0].threads; steps=$Steps; repeats=$Repeats
        median_seconds=$median; min_seconds=$times[0]; max_seconds=$times[-1]
        median_ms_per_step=1000*$median/$Steps
        median_mlups=([double]$n*$n*$n*$Steps/1e6/$median)
        population_mib=$data[0].population_mib }
}
$summary | Export-Csv -NoTypeInformation "$result/summary.csv"
$summary | Format-Table n,threads,median_ms_per_step,median_mlups,min_seconds,max_seconds
