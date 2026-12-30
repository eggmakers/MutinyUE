<#
.SYNOPSIS
  MutinyUE PPO 训练启动 / 恢复脚本。

.EXAMPLE
  # 继续训练（默认：从 runs/ppo_v2/policy.pt 续到第 150 轮，后台运行）
  .\train_ppo.ps1

  # 前台运行（Ctrl+C 可安全中断，下次再来一次就续上）
  .\train_ppo.ps1 -Foreground

  # 从头开始一个全新的 run
  .\train_ppo.ps1 -Fresh -Out runs/ppo_v3 -Iters 150

  # 查看台面
  .\train_ppo.ps1 -Watch
#>
param(
  [string]$Out = "runs/ppo_v2",
  [int]$Iters = 150,
  [int]$Workers = 10,
  [int]$StepsPerWorker = 384,
  [int]$Minibatch = 1024,
  [int]$Epochs = 4,
  [string]$Device = "cuda",
  [switch]$Fresh,
  [switch]$Foreground,
  [switch]$Watch
)

$ErrorActionPreference = "Stop"
Set-Location $PSScriptRoot

if ($Watch) {
  $log = Join-Path $Out "log.csv"
  $con = Join-Path $Out "console.log"
  Write-Host "watch of $Out (Ctrl+C to stop watching; training keeps running)"
  if (Test-Path $con) { Get-Content $con -Tail 20 }
  if (Test-Path $log) {
    Write-Host ""
    Write-Host "latest rows of $log :"
    Get-Content $log -Tail 10
    Write-Host ""
    Write-Host "live tail (Ctrl+C to exit):"
    Get-Content $log -Wait -Tail 5
  } else {
    Write-Host "no log yet at $log"
  }
  exit 0
}

$resumeArg = if ($Fresh) { "" } else { "--resume auto" }

if ($Foreground) {
  if ($Fresh) {
    python -m mutiny_rl.train --out $Out --iters $Iters --workers $Workers --steps-per-worker $StepsPerWorker --minibatch $Minibatch --epochs $Epochs --device $Device
  } else {
    python -m mutiny_rl.train --out $Out --iters $Iters --workers $Workers --steps-per-worker $StepsPerWorker --minibatch $Minibatch --epochs $Epochs --device $Device --resume auto
  }
  exit $LASTEXITCODE
}

$outDir = Join-Path (Get-Location) $Out
New-Item -ItemType Directory -Force -Path $outDir | Out-Null
$conPath = Join-Path $outDir "console.log"
$errPath = Join-Path $outDir "console.err.log"
$argLine = "-m mutiny_rl.train --out `"$Out`" --iters $Iters --workers $Workers --steps-per-worker $StepsPerWorker --minibatch $Minibatch --epochs $Epochs --device $Device"
if (-not $Fresh) { $argLine += " --resume auto" }

$p = Start-Process -FilePath "python" -ArgumentList $argLine -WorkingDirectory $PSScriptRoot -WindowStyle Hidden -PassThru -RedirectStandardOutput $conPath -RedirectStandardError $errPath
Write-Host "started training (PID $($p.Id))."
Write-Host "  console: $conPath"
Write-Host "  csv    : $(Join-Path $outDir 'log.csv')"
Write-Host "  watch  : .\train_ppo.ps1 -Out $Out -Watch"
Write-Host "  stop   : Stop-Process -Id $($p.Id)   (checkpoint is saved after every iteration)"