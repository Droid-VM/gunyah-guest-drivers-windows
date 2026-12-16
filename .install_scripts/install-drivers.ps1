$ErrorActionPreference='Continue'
$base = $PSScriptRoot
Write-Host "DroidVM ARM64 driver installer" -ForegroundColor Cyan
# Import bundled test-signing cert when present so unsigned/test-signed packages install cleanly.
$cer = Join-Path $base 'DroidVM_Test.cer'
if (Test-Path $cer) {
  Write-Host "== import certificate : DroidVM_Test.cer ==" -ForegroundColor Cyan
  foreach ($store in 'Root', 'TrustedPublisher') {
    Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\$store" | Out-Null
  }
}
# NetKVM LAST: on a protected VM, touching a live NIC can bugcheck; do the others first.
$order = @('rdmapool','pvmpower','droidvm-thermal','viostor','vioscsi','vioinput','viosnd','pvpanic','droidvm-null','viofs','NetKVM')

function Get-Pkgs {
  $r=@(); $pub=$null
  foreach($l in (pnputil /enum-drivers)){
    if($l -match 'Published Name\s*:\s*(\S+)'){ $pub=$matches[1] }
    elseif(($l -match 'Original Name\s*:\s*(\S+)') -and $pub){ $r += [pscustomobject]@{Pub=$pub;Orig=$matches[1].ToLower()}; $pub=$null }
  }
  ,$r
}
foreach($d in $order){
  $inf = Get-ChildItem (Join-Path $base "drivers\$d") -Filter *.inf -ErrorAction SilentlyContinue | Select-Object -First 1
  if(-not $inf){ Write-Host "skip $d (no inf found)" -ForegroundColor Yellow; continue }
  $orig = $inf.Name.ToLower()
  Write-Host ""
  Write-Host ("== install " + $d + " : " + $inf.Name + " ==") -ForegroundColor Cyan
  # pvmpower binds to a root-enumerated ROOT\PVMPOWER device; create the devnode
  # (idempotent, also cleans filter-era leftovers) before installing its package.
  if($d -eq 'pvmpower'){ & (Join-Path $base 'pvmpower-devnode.ps1') }
  if($d -eq 'droidvm-thermal'){ & (Join-Path $base 'droidvm-thermal-devnode.ps1') }
  $before = @(Get-Pkgs | Where-Object { $_.Orig -eq $orig } | ForEach-Object Pub)
  pnputil /add-driver $inf.FullName /install | Write-Host
  $after = @(Get-Pkgs | Where-Object { $_.Orig -eq $orig } | ForEach-Object Pub)
  $new = @($after | Where-Object { $_ -notin $before }) | Select-Object -First 1
  if(-not $new){ $new = $after | Select-Object -Last 1 }
  foreach($p in $after){ if($p -ne $new){ Write-Host ("  remove old " + $p); pnputil /delete-driver $p /uninstall | Out-Null } }
}
# Keep Windows RTC in UTC so boot-start driver signature NotBefore checks never fail in UTC+N timezones
$tzKey = 'HKLM:\SYSTEM\CurrentControlSet\Control\TimeZoneInformation'
if (-not (Test-Path $tzKey)) { New-Item -Path $tzKey -Force | Out-Null }
Set-ItemProperty -Path $tzKey -Name RealTimeIsUniversal -Type DWord -Value 1

# VirtIO-FS user-mode service (VirtioFsSvc) + WinFsp setup so shared folders auto-mount on boot.
$viofsExe = Join-Path $base 'drivers\viofs\virtiofs.exe'
if(Test-Path $viofsExe){
  Write-Host ""
  Write-Host "== setup VirtioFsSvc (VirtIO-FS shared folders) ==" -ForegroundColor Cyan
  $svcDir = Join-Path $env:ProgramFiles 'Virtio-Win\VioFS'
  $svcDst = Join-Path $svcDir 'virtiofs.exe'
  New-Item -ItemType Directory -Path $svcDir -Force | Out-Null

  $existingSvc = Get-Service -Name 'VirtioFsSvc' -ErrorAction SilentlyContinue
  if($existingSvc -and $existingSvc.Status -ne 'Stopped'){
    Stop-Service -Name 'VirtioFsSvc' -Force -ErrorAction SilentlyContinue
  }
  Copy-Item -Path $viofsExe -Destination $svcDst -Force

  # Ensure WinFsp is installed (required by virtiofs.exe to expose the shared folder drive letter).
  if(-not (Get-Service -Name 'WinFsp.Launcher' -ErrorAction SilentlyContinue)){
    $localMsi = Get-ChildItem $base -Filter 'winfsp*.msi' -ErrorAction SilentlyContinue | Select-Object -First 1
    $downloadedMsi = $false
    $msiPath = if($localMsi){ $localMsi.FullName } else { Join-Path $env:TEMP 'winfsp-2.2.26323.msi' }
    $winfspSha256 = '36CE01F9EEDBBE6842B7FB4BEDC79D7D4F71983E8ACEB6877B46A07B331C7E19'
    if(-not $localMsi){
      $winfspUrl = 'https://github.com/winfsp/winfsp/releases/download/v2.2/winfsp-2.2.26323.msi'
      Write-Host "  WinFsp not found; downloading $winfspUrl ..."
      try {
        Invoke-WebRequest -Uri $winfspUrl -OutFile $msiPath -UseBasicParsing -TimeoutSec 30
        $downloadedMsi = $true
        $actualHash = (Get-FileHash -Path $msiPath -Algorithm SHA256).Hash
        if($actualHash -ine $winfspSha256){
          Write-Host "  ERROR: WinFsp MSI SHA-256 mismatch (expected $winfspSha256, got $actualHash); aborting install." -ForegroundColor Red
          Remove-Item -Path $msiPath -Force -ErrorAction SilentlyContinue
          $msiPath = $null
          $downloadedMsi = $false
        }
      } catch {
        Write-Host "  WARN: could not download WinFsp (offline?): $($_.Exception.Message)" -ForegroundColor Yellow
        Write-Host "  Install WinFsp manually, then run: Start-Service VirtioFsSvc" -ForegroundColor Yellow
        if(Test-Path $msiPath){ Remove-Item -Path $msiPath -Force -ErrorAction SilentlyContinue }
        $msiPath = $null
        $downloadedMsi = $false
      }
    }
    if($msiPath -and (Test-Path $msiPath)){
      try {
        Write-Host "  installing WinFsp ($msiPath)..."
        $p = Start-Process msiexec.exe -ArgumentList '/i',"`"$msiPath`"",'/qn','/norestart' -Wait -PassThru
        if($p.ExitCode -ne 0 -and $p.ExitCode -ne 3010){
          Write-Host "  WARN: WinFsp msiexec failed with exit code $($p.ExitCode)" -ForegroundColor Yellow
        } else {
          Write-Host "  WinFsp installed (msiexec exit: $($p.ExitCode))"
        }
      } finally {
        if($downloadedMsi -and (Test-Path $msiPath)){
          Remove-Item -Path $msiPath -Force -ErrorAction SilentlyContinue
        }
      }
    }
  }

  # Register VirtioFsSvc idempotently (depends on WinFsp.Launcher + VirtioFsDrv, starts on boot).
  # Use Start-Process with a raw argument string so PowerShell 5.1 does not double-quote binPath=.
  $scVerb = if($existingSvc){ 'config' } else { 'create' }
  $scArgs = "$scVerb VirtioFsSvc binPath= `"\`"$svcDst\`"`" start= auto depend= WinFsp.Launcher/VirtioFsDrv DisplayName= `"VirtIO FS Service`""
  $scProc = Start-Process -FilePath 'sc.exe' -ArgumentList $scArgs -Wait -NoNewWindow -PassThru
  if($scProc.ExitCode -ne 0){
    Write-Host "  WARN: sc.exe $scVerb VirtioFsSvc failed with exit code $($scProc.ExitCode)" -ForegroundColor Yellow
  }

  if(Get-Service -Name 'WinFsp.Launcher' -ErrorAction SilentlyContinue){
    Start-Service -Name 'WinFsp.Launcher' -ErrorAction SilentlyContinue
    $hasFsDev = Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -match 'VEN_1AF4&DEV_105A' -and $_.Status -eq 'OK' }
    if($hasFsDev){
      Start-Service -Name 'VirtioFsSvc' -ErrorAction SilentlyContinue
      $st = (Get-Service -Name 'VirtioFsSvc' -ErrorAction SilentlyContinue).Status
      Write-Host "  VirtioFsSvc status: $st" -ForegroundColor Green
    } else {
      Write-Host "  VirtioFsSvc registered (will auto-mount when a VirtIO-FS shared folder is attached)."
    }
  }
}

Write-Host ""
Write-Host "DONE. Reboot so the boot drivers (viostor/rdmapool) load the new version." -ForegroundColor Green
