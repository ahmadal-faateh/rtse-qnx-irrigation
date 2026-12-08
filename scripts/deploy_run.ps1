param([string]$Ip = "192.168.56.101")
Set-Location (Split-Path $PSScriptRoot)
New-Item -ItemType Directory -Force traces | Out-Null
$sdp = "call %USERPROFILE%\qnx800\qnxsdp-env.bat >nul"

cmd /c "$sdp && make"
if ($LASTEXITCODE -ne 0) { throw "build failed" }

$sh = (Resolve-Path scripts\run_all.sh).Path
[IO.File]::WriteAllText($sh, ([IO.File]::ReadAllText($sh) -replace "`r`n", "`n"))

$gdb = "ntox86_64-gdb -batch -ex ""target qnx ${Ip}:8000"""
$up = "edge_controller", "ipc_security_broker", "telemetry_client" |
    ForEach-Object { "-ex ""upload build/$_ /tmp/$_""" }
cmd /c "$sdp && $gdb $($up -join ' ') -ex ""upload scripts/run_all.sh /tmp/run_all.sh"" -ex ""set nto-executable /bin/sh"" -ex ""set args /tmp/run_all.sh"" -ex run 2>&1" |
    Where-Object { $_ -notmatch 'Detaching' } | Tee-Object traces\full_run_output.txt

$down = "baseline.csv", "baseline.kev", "baseline.log", "resolution.csv", "resolution.kev",
        "resolution.log", "security.log", "deadlock.log", "watchdog.log", "watchdog.csv",
        "broker.log" | ForEach-Object { "-ex ""download /tmp/results/$_ traces/$_""" }
cmd /c "$sdp && $gdb $($down -join ' ') 2>&1" | Out-Null
Write-Host "Results are in traces\"
