$ErrorActionPreference = 'Continue'
$base = $PSScriptRoot
Write-Host "Qualcomm Platform ARM64 Driver Installer (Phase 1 / Online)" -ForegroundColor Cyan

# Import test-signing certificate
$cer = Join-Path $base 'QcPlatform_Test.cer'
if (Test-Path $cer) {
  Write-Host "== import certificate: QcPlatform_Test.cer ==" -ForegroundColor Cyan
  foreach ($store in 'Root', 'TrustedPublisher') {
    Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\$store" | Out-Null
  }
}

# Create ROOT\QCOM_POWER and ROOT\QCOM_THERMAL devnodes
& (Join-Path $base 'pvmpower-devnode.ps1')

# Stage & install all Qualcomm-branded platform drivers (qcnet LAST)
$order = @(
  'qcdmapool', 'qcpower', 'qcstor', 'qcscsi', 'qchid', 'qcaudio',
  'qcsharedfs', 'qcwatchdog', 'qcthermal', 'qcplatform_misc', 'qcnet'
)

function Get-Pkgs {
  $r = @(); $pub = $null
  foreach ($l in (pnputil /enum-drivers)) {
    if ($l -match 'Published Name\s*:\s*(\S+)') { $pub = $matches[1] }
    elseif (($l -match 'Original Name\s*:\s*(\S+)') -and $pub) {
      $r += [pscustomobject]@{ Pub = $pub; Orig = $matches[1].ToLower() }
      $pub = $null
    }
  }
  ,$r
}

foreach ($d in $order) {
  $inf = Get-ChildItem (Join-Path $base "drivers\$d") -Filter *.inf -ErrorAction SilentlyContinue | Select-Object -First 1
  if (-not $inf) { Write-Host "skip $d (no inf found)" -ForegroundColor Yellow; continue }
  $orig = $inf.Name.ToLower()
  Write-Host ""
  Write-Host ("== install " + $d + " : " + $inf.Name + " ==") -ForegroundColor Cyan
  $before = @(Get-Pkgs | Where-Object { $_.Orig -eq $orig } | ForEach-Object Pub)
  pnputil /add-driver $inf.FullName /install | Write-Host
  $after = @(Get-Pkgs | Where-Object { $_.Orig -eq $orig } | ForEach-Object Pub)
  $new = @($after | Where-Object { $_ -notin $before }) | Select-Object -First 1
  if (-not $new) { $new = $after | Select-Object -Last 1 }
  foreach ($p in $after) {
    if ($p -ne $new) {
      Write-Host ("  remove old " + $p)
      pnputil /delete-driver $p /force | Out-Null
    }
  }
}

# Pre-seed Boot-Start services for QcDmaPool (ACPI\QCOM8652) and QcStor (PCI\VEN_17CB&DEV_8642)
# so first boot onto the stealth crosvm + edk2-gunyah never hits 0x7B INACCESSIBLE_BOOT_DEVICE.
Write-Host ""
Write-Host "== pre-seeding Boot-Start QcDmaPool & QcStor ==" -ForegroundColor Cyan
$qcdmaSrc = Join-Path $base 'drivers\qcdmapool\qcdmapool.sys'
$qcstorSrc = Join-Path $base 'drivers\qcstor\qcstor.sys'
if (Test-Path $qcdmaSrc) {
  Copy-Item $qcdmaSrc 'C:\Windows\System32\drivers\qcdmapool.sys' -Force
  if (-not (Test-Path 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool')) {
    New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Force | Out-Null
  }
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Name Type -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Name Start -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Name ErrorControl -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Name ImagePath -Type ExpandString -Value 'System32\drivers\qcdmapool.sys'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Name Group -Type String -Value 'System Bus Extender'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool' -Name DisplayName -Type String -Value 'Qualcomm System DMA Pool Service'
  $wdfKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\QcDmaPool\Parameters\Wdf'
  New-Item -Path $wdfKey -Force | Out-Null
  Set-ItemProperty $wdfKey -Name KmdfLibraryVersion -Type String -Value '1.15'
  Set-ItemProperty $wdfKey -Name WdfMajorVersion -Type DWord -Value 1
  Set-ItemProperty $wdfKey -Name WdfMinorVersion -Type DWord -Value 15
  $cdd1 = 'HKLM:\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\ACPI#QCOM8652'
  New-Item -Path $cdd1 -Force | Out-Null
  Set-ItemProperty $cdd1 -Name Service -Type String -Value 'QcDmaPool'
  Set-ItemProperty $cdd1 -Name ClassGUID -Type String -Value '{4d36e97d-e325-11ce-bfc1-08002be10318}'
}
if (Test-Path $qcstorSrc) {
  Copy-Item $qcstorSrc 'C:\Windows\System32\drivers\qcstor.sys' -Force
  if (-not (Test-Path 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor')) {
    New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Force | Out-Null
  }
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Name Type -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Name Start -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Name ErrorControl -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Name ImagePath -Type ExpandString -Value 'System32\drivers\qcstor.sys'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Name Group -Type String -Value 'SCSI miniport'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor' -Name DisplayName -Type String -Value 'Qualcomm UFS/NVMe Storage Controller'
  New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor\Parameters\PnpInterface' -Force | Out-Null
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor\Parameters\PnpInterface' -Name '5' -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor\Parameters' -Name BusType -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor\Parameters' -Name DmaRemappingCompatible -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor\Parameters' -Name DisableCompletionPoll -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QcStor\Parameters' -Name PollIntervalUs -Type DWord -Value 1000
  foreach ($h in @('PCI#VEN_17CB&DEV_8642&SUBSYS_864217CB&REV_01', 'PCI#VEN_17CB&DEV_8642')) {
    $cdd = "HKLM:\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\$h"
    New-Item -Path $cdd -Force | Out-Null
    Set-ItemProperty $cdd -Name Service -Type String -Value 'QcStor'
    Set-ItemProperty $cdd -Name ClassGUID -Type String -Value '{4D36E97B-E325-11CE-BFC1-08002BE10318}'
  }
}

# Configure Shared Folder service (QcSharedFsSvc)
$fsExe = Join-Path $base 'drivers\qcsharedfs\qcsharedfs.exe'
if (Test-Path $fsExe) {
  Write-Host ""
  Write-Host "== configure Qualcomm Storage Bridge (QcSharedFsSvc) ==" -ForegroundColor Cyan
  $fsDir = 'C:\Program Files\Qualcomm\StorageBridge'
  New-Item -ItemType Directory -Path $fsDir -Force | Out-Null
  $dstExe = Join-Path $fsDir 'qcsharedfs.exe'
  Stop-Service 'QcSharedFsSvc' -Force -ErrorAction SilentlyContinue
  Copy-Item $fsExe $dstExe -Force
  if (Get-Service 'WinFsp.Launcher' -ErrorAction SilentlyContinue) {
    sc.exe delete QcSharedFsSvc 2>$null | Out-Null
    & sc.exe create QcSharedFsSvc 'binPath=' "`"$dstExe`"" 'start=' 'auto' 'depend=' 'WinFsp.Launcher/QcSharedFsDrv' 'DisplayName=' 'Qualcomm Storage Bridge Service' | Out-Null
  }
}

Write-Host ""
Write-Host "Phase 1 staging DONE. Now install the stealth GPU driver, shut down VM, swap edk2 + crosvm, and boot." -ForegroundColor Green
