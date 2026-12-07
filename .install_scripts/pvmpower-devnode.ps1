# Root-enumerated devnode helper for QcPower (ROOT\QCOM_POWER) & QcThermal (ROOT\QCOM_THERMAL).
$ErrorActionPreference = 'Continue'

Add-Type -ErrorAction SilentlyContinue @"
using System;
using System.Runtime.InteropServices;
public static class QcDevNode {
    [StructLayout(LayoutKind.Sequential)]
    public struct SP_DEVINFO_DATA { public uint cbSize; public Guid ClassGuid; public uint DevInst; public IntPtr Reserved; }
    [DllImport("setupapi.dll", SetLastError=true)]
    public static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid ClassGuid, IntPtr hwndParent);
    [DllImport("setupapi.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    public static extern bool SetupDiCreateDeviceInfoW(IntPtr DeviceInfoSet, string DeviceName, ref Guid ClassGuid, string DeviceDescription, IntPtr hwndParent, uint CreationFlags, ref SP_DEVINFO_DATA DeviceInfoData);
    [DllImport("setupapi.dll", CharSet=CharSet.Unicode, SetLastError=true)]
    public static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr DeviceInfoSet, ref SP_DEVINFO_DATA DeviceInfoData, uint Property, byte[] PropertyBuffer, uint PropertyBufferSize);
    [DllImport("setupapi.dll", SetLastError=true)]
    public static extern bool SetupDiCallClassInstaller(uint InstallFunction, IntPtr DeviceInfoSet, ref SP_DEVINFO_DATA DeviceInfoData);
    [DllImport("setupapi.dll", SetLastError=true)]
    public static extern bool SetupDiDestroyDeviceInfoList(IntPtr DeviceInfoSet);
}
"@

$DICD_GENERATE_ID = 1; $SPDRP_HARDWAREID = 1; $DIF_REGISTERDEVICE = 0x19
$classSystem = [Guid]'4d36e97d-e325-11ce-bfc1-08002be10318'

function Ensure-RootDevNode([string]$ShortName, [string]$Hwid, [string]$Desc) {
  $have = Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like "$Hwid\*" }
  if ($have) {
    Write-Host "devnode already present: $($have.InstanceId | Select-Object -First 1)"
    return
  }
  $set = [QcDevNode]::SetupDiCreateDeviceInfoList([ref]$classSystem, [IntPtr]::Zero)
  if ($set -eq [IntPtr]::Zero -or $set -eq [IntPtr](-1)) {
    Write-Host "devnode: SetupDiCreateDeviceInfoList failed for $Hwid" -ForegroundColor Red
    return
  }
  try {
    $dev = New-Object QcDevNode+SP_DEVINFO_DATA
    $dev.cbSize = [uint32][Runtime.InteropServices.Marshal]::SizeOf([type][QcDevNode+SP_DEVINFO_DATA])
    if (-not [QcDevNode]::SetupDiCreateDeviceInfoW($set, $ShortName, [ref]$classSystem, $Desc, [IntPtr]::Zero, $DICD_GENERATE_ID, [ref]$dev)) {
      Write-Host "devnode: SetupDiCreateDeviceInfoW failed for $Hwid ($([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" -ForegroundColor Red
      return
    }
    $bytes = [Text.Encoding]::Unicode.GetBytes("$Hwid`0`0")
    if (-not [QcDevNode]::SetupDiSetDeviceRegistryPropertyW($set, [ref]$dev, $SPDRP_HARDWAREID, $bytes, [uint32]$bytes.Length)) {
      Write-Host "devnode: set HardwareID failed for $Hwid ($([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" -ForegroundColor Red
      return
    }
    if (-not [QcDevNode]::SetupDiCallClassInstaller($DIF_REGISTERDEVICE, $set, [ref]$dev)) {
      Write-Host "devnode: DIF_REGISTERDEVICE failed for $Hwid ($([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" -ForegroundColor Red
      return
    }
    Write-Host "created $Hwid devnode"
  } finally {
    [void][QcDevNode]::SetupDiDestroyDeviceInfoList($set)
  }
}

Ensure-RootDevNode 'QCOM_POWER'   'ROOT\QCOM_POWER'   'Qualcomm Power Engine Plug-in'
Ensure-RootDevNode 'QCOM_THERMAL' 'ROOT\QCOM_THERMAL' 'Qualcomm Snapdragon Thermal Zone Sensor'

pnputil /scan-devices | Out-Null
