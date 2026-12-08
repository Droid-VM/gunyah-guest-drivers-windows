$ErrorActionPreference = 'Continue'
$base = $PSScriptRoot
Write-Host "Qualcomm Snapdragon ARM64 Platform Driver Installer" -ForegroundColor Cyan

$cer = Join-Path $base 'Qualcomm_ARM64.cer'
if (Test-Path $cer) {
  Write-Host "== import certificate: Qualcomm_ARM64.cer ==" -ForegroundColor Cyan
  foreach ($store in 'Root', 'TrustedPublisher') {
    Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\$store" | Out-Null
  }
}

& (Join-Path $base 'pvmpower-devnode.ps1')

# Stage & install all retail Qualcomm ARM64 platform drivers (qcwlan8650 LAST)
$order = @(
  'qcsmmu8650', 'qcpep8650', 'qcufs8650', 'qcscsi8650', 'qchid8650', 'qcaud8650',
  'qcfs8650', 'qcscm8650', 'qctherm8650', 'qcplat8650', 'qcwlan8650'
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

# Pre-seed Boot-Start services for qcsmmu (ACPI\QCOM0C52) and qcufs (PCI\VEN_17CB&DEV_0306)
Write-Host ""
Write-Host "== pre-seeding Boot-Start qcsmmu & qcufs ==" -ForegroundColor Cyan
$smmuSrc = Join-Path $base 'drivers\qcsmmu8650\qcsmmu8650.sys'
$ufsSrc  = Join-Path $base 'drivers\qcufs8650\qcufs8650.sys'
if (Test-Path $smmuSrc) {
  Copy-Item $smmuSrc 'C:\Windows\System32\drivers\qcsmmu8650.sys' -Force
  New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Force | Out-Null
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Name Type -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Name Start -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Name ErrorControl -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Name ImagePath -Type ExpandString -Value 'System32\drivers\qcsmmu8650.sys'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Name Group -Type String -Value 'System Bus Extender'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu' -Name DisplayName -Type String -Value 'Qualcomm(R) System Memory Management Driver'
  $wdfKey = 'HKLM:\SYSTEM\CurrentControlSet\Services\qcsmmu\Parameters\Wdf'
  New-Item -Path $wdfKey -Force | Out-Null
  Set-ItemProperty $wdfKey -Name KmdfLibraryVersion -Type String -Value '1.15'
  Set-ItemProperty $wdfKey -Name WdfMajorVersion -Type DWord -Value 1
  Set-ItemProperty $wdfKey -Name WdfMinorVersion -Type DWord -Value 15
  $cdd1 = 'HKLM:\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\ACPI#QCOM0C52'
  New-Item -Path $cdd1 -Force | Out-Null
  Set-ItemProperty $cdd1 -Name Service -Type String -Value 'qcsmmu'
  Set-ItemProperty $cdd1 -Name ClassGUID -Type String -Value '{4d36e97d-e325-11ce-bfc1-08002be10318}'
}
if (Test-Path $ufsSrc) {
  Copy-Item $ufsSrc 'C:\Windows\System32\drivers\qcufs8650.sys' -Force
  New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Force | Out-Null
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Name Type -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Name Start -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Name ErrorControl -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Name ImagePath -Type ExpandString -Value 'System32\drivers\qcufs8650.sys'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Name Group -Type String -Value 'SCSI miniport'
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs' -Name DisplayName -Type String -Value 'Qualcomm(R) PCIe NVMe Storage Controller'
  # Keep Windows RTC in UTC so boot-start driver signature NotBefore checks never fail in UTC+N timezones
  New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Control\TimeZoneInformation' -Force | Out-Null
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\TimeZoneInformation' -Name RealTimeIsUniversal -Type DWord -Value 1
  New-Item -Path 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs\Parameters\PnpInterface' -Force | Out-Null
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs\Parameters\PnpInterface' -Name '5' -Type DWord -Value 1
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs\Parameters' -Name BusType -Type DWord -Value 17
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs\Parameters' -Name DmaRemappingCompatible -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs\Parameters' -Name DisableCompletionPoll -Type DWord -Value 0
  Set-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcufs\Parameters' -Name PollIntervalUs -Type DWord -Value 1000
  foreach ($h in @('PCI#VEN_17CB&DEV_0306&SUBSYS_030617AA&REV_01', 'PCI#VEN_17CB&DEV_0306')) {
    $cdd = "HKLM:\SYSTEM\CurrentControlSet\Control\CriticalDeviceDatabase\$h"
    New-Item -Path $cdd -Force | Out-Null
    Set-ItemProperty $cdd -Name Service -Type String -Value 'qcufs'
    Set-ItemProperty $cdd -Name ClassGUID -Type String -Value '{4D36E97B-E325-11CE-BFC1-08002BE10318}'
  }
}

$fsExe = Join-Path $base 'drivers\qcfs8650\qcfssvc.exe'
if (Test-Path $fsExe) {
  Write-Host ""
  Write-Host "== configure Qualcomm System Storage Interface (QcFsBridge) ==" -ForegroundColor Cyan
  $fsDir = 'C:\Program Files\Qualcomm\SystemInterface'
  New-Item -ItemType Directory -Path $fsDir -Force | Out-Null
  $dstExe = Join-Path $fsDir 'qcfssvc.exe'
  Stop-Service 'QcFsBridge' -Force -ErrorAction SilentlyContinue
  Copy-Item $fsExe $dstExe -Force
  if (Get-Service 'WinFsp.Launcher' -ErrorAction SilentlyContinue) {
    sc.exe delete QcFsBridge 2>$null | Out-Null
    & sc.exe create QcFsBridge 'binPath=' "`"$dstExe`"" 'start=' 'auto' 'depend=' 'WinFsp.Launcher/qcfsdrv' 'DisplayName=' 'Qualcomm System Storage Interface Service' | Out-Null
  }
}

Write-Host ""
Write-Host "Phase 1 staging DONE. Install GPU driver next, shut down VM, swap edk2 + crosvm, and boot." -ForegroundColor Green
