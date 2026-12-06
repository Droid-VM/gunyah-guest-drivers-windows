$ErrorActionPreference='Continue'
$base = $PSScriptRoot
Write-Host "DroidVM ARM64 driver installer" -ForegroundColor Cyan

# Import test-signing certificate if bundled (required when installing outside pre-built image)
$cer = Join-Path $base 'DroidVM_Test.cer'
if (Test-Path $cer) {
  Write-Host "== import certificate : DroidVM_Test.cer ==" -ForegroundColor Cyan
  foreach ($store in 'Root', 'TrustedPublisher') {
    Import-Certificate -FilePath $cer -CertStoreLocation "Cert:\LocalMachine\$store" | Out-Null
  }
}

# NetKVM LAST: on a protected VM, touching a live NIC can bugcheck; do the others first.
$order = @('rdmapool','pvmpower','viostor','vioscsi','vioinput','viosnd','viofs','pvpanic','droidvm-null','NetKVM')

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
  $before = @(Get-Pkgs | Where-Object { $_.Orig -eq $orig } | ForEach-Object Pub)
  pnputil /add-driver $inf.FullName /install | Write-Host
  $after = @(Get-Pkgs | Where-Object { $_.Orig -eq $orig } | ForEach-Object Pub)
  $new = @($after | Where-Object { $_ -notin $before }) | Select-Object -First 1
  if(-not $new){ $new = $after | Select-Object -Last 1 }
  foreach($p in $after){ if($p -ne $new){ Write-Host ("  remove old " + $p); pnputil /delete-driver $p /force | Out-Null } }
}

# Configure VirtIO-FS Shared Folder service (WinFsp ARM64 + VirtioFsSvc) if viofs is present
$viofsExe = Join-Path $base 'drivers\viofs\virtiofs.exe'
if (Test-Path $viofsExe) {
  Write-Host ""
  Write-Host "== configure VirtIO-FS Shared Folder (VirtioFsSvc) ==" -ForegroundColor Cyan
  $viofsDir = 'C:\Program Files\Virtio-Win\VioFS'
  New-Item -ItemType Directory -Path $viofsDir -Force | Out-Null
  $dstExe = Join-Path $viofsDir 'virtiofs.exe'
  Copy-Item $viofsExe $dstExe -Force
  if (-not (Get-Service 'WinFsp.Launcher' -ErrorAction SilentlyContinue)) {
    $msi = Join-Path $env:TEMP 'winfsp-arm64.msi'
    try {
      Invoke-WebRequest -Uri 'https://github.com/winfsp/winfsp/releases/download/v2.2/winfsp-2.2.26323.msi' -OutFile $msi -UseBasicParsing
      Start-Process msiexec.exe -ArgumentList '/i',$msi,'/qn','/norestart' -Wait
    } catch {
      Write-Host "  WinFsp download skipped (offline?): $_" -ForegroundColor Yellow
    }
  }
  if (Get-Service 'WinFsp.Launcher' -ErrorAction SilentlyContinue) {
    sc.exe delete VirtioFsSvc 2>$null | Out-Null
    & sc.exe create VirtioFsSvc 'binPath=' "`"$dstExe`"" 'start=' 'auto' 'depend=' 'WinFsp.Launcher/VirtioFsDrv' 'DisplayName=' 'VirtIO FS Service' | Out-Null
    Start-Service 'WinFsp.Launcher' -ErrorAction SilentlyContinue
    Start-Service 'VirtioFsSvc' -ErrorAction SilentlyContinue
  }
}

Write-Host ""
Write-Host "DONE. Reboot so the boot drivers (viostor/rdmapool/vioinput) load the new version." -ForegroundColor Green
