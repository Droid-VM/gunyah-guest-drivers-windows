# droidvm-thermal devnode helper (idempotent, requires admin).
#
# droidvm_thermal.sys binds to a ROOT-ENUMERATED software device (ROOT\DROIDVM_THERMAL)
# so it sits in the PnP tree and publishes WMI MSAcpi_ThermalZoneTemperature +
# \\.\DroidVmThermal. INF staging (pnputil /add-driver) does NOT create devnodes,
# so this script:
#   1. creates the ROOT\DROIDVM_THERMAL devnode via SetupAPI if it does not exist,
#   2. runs pnputil /scan-devices so PnP binds the staged driver to the devnode.
$ErrorActionPreference='Continue'

Add-Type -ErrorAction SilentlyContinue @"
using System;
using System.Runtime.InteropServices;
public static class DroidVmThermalDevNode {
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

# --- 1. create ROOT\DROIDVM_THERMAL devnode (persists across boots) ---
$have = Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'ROOT\DROIDVM_THERMAL\*' }
if ($have) {
  Write-Host "droidvm-thermal devnode already present: $($have.InstanceId | Select-Object -First 1)"
} else {
  $classSystem = [Guid]'4d36e97d-e325-11ce-bfc1-08002be10318'
  $set = [DroidVmThermalDevNode]::SetupDiCreateDeviceInfoList([ref]$classSystem, [IntPtr]::Zero)
  if ($set -eq [IntPtr]::Zero -or $set -eq [IntPtr](-1)) {
    Write-Host "devnode: SetupDiCreateDeviceInfoList failed" -ForegroundColor Red
  } else {
    try {
      $dev = New-Object DroidVmThermalDevNode+SP_DEVINFO_DATA
      $dev.cbSize = [uint32][Runtime.InteropServices.Marshal]::SizeOf([type][DroidVmThermalDevNode+SP_DEVINFO_DATA])
      if (-not [DroidVmThermalDevNode]::SetupDiCreateDeviceInfoW($set, 'DROIDVM_THERMAL', [ref]$classSystem, 'DroidVM CPU/GPU Thermal Sensor', [IntPtr]::Zero, $DICD_GENERATE_ID, [ref]$dev)) {
        Write-Host "devnode: SetupDiCreateDeviceInfo failed ($([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" -ForegroundColor Red
      } else {
        # REG_MULTI_SZ "ROOT\DROIDVM_THERMAL" + double NUL, UTF-16LE
        $hwid = [Text.Encoding]::Unicode.GetBytes("ROOT\DROIDVM_THERMAL`0`0")
        if (-not [DroidVmThermalDevNode]::SetupDiSetDeviceRegistryPropertyW($set, [ref]$dev, $SPDRP_HARDWAREID, $hwid, [uint32]$hwid.Length)) {
          Write-Host "devnode: set HardwareID failed ($([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" -ForegroundColor Red
        } elseif (-not [DroidVmThermalDevNode]::SetupDiCallClassInstaller($DIF_REGISTERDEVICE, $set, [ref]$dev)) {
          Write-Host "devnode: DIF_REGISTERDEVICE failed ($([Runtime.InteropServices.Marshal]::GetLastWin32Error()))" -ForegroundColor Red
        } else {
          Write-Host "created ROOT\DROIDVM_THERMAL devnode"
        }
      }
    } finally {
      [void][DroidVmThermalDevNode]::SetupDiDestroyDeviceInfoList($set)
    }
  }
}

# --- 2. let PnP bind whatever is staged in the driver store to the new devnode ---
pnputil /scan-devices | Out-Null
