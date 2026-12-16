/*
 * droidvm_thermal.c - DroidVM CPU & GPU Thermal Zone WMI / IOCTL driver (KMDF)
 *
 * Queries live host SoC temperatures from virtio_wddm_rs.sys via the kernel
 * callback object \Callback\DroidVmThermal and exposes:
 *   1. Standard WMI MSAcpi_ThermalZoneTemperature (root\WMI) instances:
 *        - Instance 0: CPU (Snapdragon SoC)
 *        - Instance 1: GPU (Adreno)
 *   2. Direct IOCTL_DROIDVM_GET_THERMAL on \\.\DroidVmThermal returning
 *      exact millidegrees C for CPU, GPU, SoC + live GPU frequency & busy %.
 */

#include <ntddk.h>
#include <wdf.h>
#include <initguid.h>

#define DROIDVM_THERMAL_MAGIC     0x54454D50u /* "TEMP" */

#define IOCTL_DROIDVM_GET_THERMAL CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)

// {A1BC18C0-A7C8-11d1-BF3C-00A0C9062910} — standard root\WMI MSAcpi_ThermalZoneTemperature
DEFINE_GUID(MSAcpi_ThermalZoneTemperature_GUID,
            0xa1bc18c0,
            0xa7c8,
            0x11d1,
            0xbf,
            0x3c,
            0x00,
            0xa0,
            0xc9,
            0x06,
            0x29,
            0x10);

typedef struct _DROIDVM_THERMAL_DATA
{
    ULONG Magic;
    ULONG Version;
    LONG GpuTempMilliC;
    LONG CpuTempMilliC;
    ULONG GpuFreqKHz;
    ULONG GpuMaxFreqKHz;
    ULONG GpuBusyPct;
    LONG SocTempMilliC;
} DROIDVM_THERMAL_DATA, *PDROIDVM_THERMAL_DATA;

typedef struct _MSACPI_THERMAL_ZONE_TEMPERATURE
{
    ULONG ThermalStamp;
    ULONG ThermalConstant1;
    ULONG ThermalConstant2;
    ULONG Reserved;
    ULONG SamplingPeriod;
    ULONG CurrentTemperature;
    ULONG PassiveTripPoint;
    ULONG CriticalTripPoint;
    ULONG ActiveTripPointCount;
    ULONG ActiveTripPoint[10];
} MSACPI_THERMAL_ZONE_TEMPERATURE, *PMSACPI_THERMAL_ZONE_TEMPERATURE;

typedef struct _DEVICE_CONTEXT
{
    PCALLBACK_OBJECT CallbackObject;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext)

typedef struct _THERMAL_WMI_CONTEXT
{
    ULONG ZoneId; /* 0 = CPU, 1 = GPU */
} THERMAL_WMI_CONTEXT, *PTHERMAL_WMI_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(THERMAL_WMI_CONTEXT, GetThermalWmiContext)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD ThermalEvtDeviceAdd;
EVT_WDF_OBJECT_CONTEXT_CLEANUP ThermalEvtDeviceCleanup;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL ThermalEvtIoDeviceControl;
EVT_WDF_WMI_INSTANCE_QUERY_INSTANCE ThermalEvtWmiQueryInstance;

static BOOLEAN QueryHostThermal(_In_ PDEVICE_CONTEXT DevCtx, _Out_ PDROIDVM_THERMAL_DATA OutData)
{
    RtlZeroMemory(OutData, sizeof(*OutData));

    if (DevCtx->CallbackObject == NULL)
    {
        return FALSE;
    }

    ExNotifyCallback(DevCtx->CallbackObject, OutData, NULL);

    /* If gpu-wddm woke its PASSIVE_LEVEL refresher, wait briefly and re-read once */
    if (OutData->Magic != DROIDVM_THERMAL_MAGIC && KeGetCurrentIrql() == PASSIVE_LEVEL)
    {
        LARGE_INTEGER delay;
        delay.QuadPart = -25 * 10000LL; /* 25 ms */
        KeDelayExecutionThread(KernelMode, FALSE, &delay);
        ExNotifyCallback(DevCtx->CallbackObject, OutData, NULL);
    }

    return (OutData->Magic == DROIDVM_THERMAL_MAGIC);
}

NTSTATUS ThermalEvtWmiQueryInstance(_In_ WDFWMIINSTANCE WmiInstance,
                                    _In_ ULONG OutBufferSize,
                                    _Out_writes_bytes_to_(OutBufferSize, *BufferUsed) PVOID OutBuffer,
                                    _Out_ PULONG BufferUsed)
{
    WDFDEVICE device = WdfWmiInstanceGetDevice(WmiInstance);
    PDEVICE_CONTEXT devCtx = GetDeviceContext(device);
    PTHERMAL_WMI_CONTEXT wmiCtx = GetThermalWmiContext(WmiInstance);
    DROIDVM_THERMAL_DATA data;
    PMSACPI_THERMAL_ZONE_TEMPERATURE tz;
    LONG tempMc;
    ULONG deciKelvin;

    if (OutBufferSize < sizeof(MSACPI_THERMAL_ZONE_TEMPERATURE))
    {
        *BufferUsed = sizeof(MSACPI_THERMAL_ZONE_TEMPERATURE);
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(OutBuffer, sizeof(MSACPI_THERMAL_ZONE_TEMPERATURE));
    tz = (PMSACPI_THERMAL_ZONE_TEMPERATURE)OutBuffer;

    if (QueryHostThermal(devCtx, &data))
    {
        tempMc = (wmiCtx->ZoneId == 0) ? data.CpuTempMilliC : data.GpuTempMilliC;
        if (tempMc > -273000 && tempMc < 200000)
        {
            deciKelvin = (ULONG)((tempMc / 100) + 2732);
        }
        else
        {
            deciKelvin = 2732;
        }
    }
    else
    {
        deciKelvin = 2732;
    }

    tz->ThermalStamp = 1;
    tz->ThermalConstant1 = 1;
    tz->ThermalConstant2 = 1;
    tz->SamplingPeriod = 10; /* 1.0s */
    tz->CurrentTemperature = deciKelvin;
    tz->PassiveTripPoint = 3582;  /* 85.0 C */
    tz->CriticalTripPoint = 3782; /* 105.0 C */
    tz->ActiveTripPointCount = 0;

    *BufferUsed = sizeof(MSACPI_THERMAL_ZONE_TEMPERATURE);
    return STATUS_SUCCESS;
}

VOID ThermalEvtIoDeviceControl(_In_ WDFQUEUE Queue,
                               _In_ WDFREQUEST Request,
                               _In_ size_t OutputBufferLength,
                               _In_ size_t InputBufferLength,
                               _In_ ULONG IoControlCode)
{
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    size_t bytes = 0;

    UNREFERENCED_PARAMETER(InputBufferLength);

    if (IoControlCode == IOCTL_DROIDVM_GET_THERMAL)
    {
        PVOID outBuf = NULL;

        if (OutputBufferLength < sizeof(DROIDVM_THERMAL_DATA))
        {
            status = STATUS_BUFFER_TOO_SMALL;
        }
        else
        {
            status = WdfRequestRetrieveOutputBuffer(Request, sizeof(DROIDVM_THERMAL_DATA), &outBuf, NULL);
            if (NT_SUCCESS(status))
            {
                PDEVICE_CONTEXT devCtx = GetDeviceContext(WdfIoQueueGetDevice(Queue));
                DROIDVM_THERMAL_DATA data;
                if (QueryHostThermal(devCtx, &data))
                {
                    RtlCopyMemory(outBuf, &data, sizeof(data));
                    bytes = sizeof(data);
                    status = STATUS_SUCCESS;
                }
                else
                {
                    status = STATUS_DEVICE_NOT_READY;
                }
            }
        }
    }

    WdfRequestCompleteWithInformation(Request, status, bytes);
}

VOID ThermalEvtDeviceCleanup(_In_ WDFOBJECT DeviceObject)
{
    PDEVICE_CONTEXT devCtx = GetDeviceContext((WDFDEVICE)DeviceObject);
    if (devCtx->CallbackObject != NULL)
    {
        ObDereferenceObject(devCtx->CallbackObject);
        devCtx->CallbackObject = NULL;
    }
}

NTSTATUS ThermalEvtDeviceAdd(_In_ WDFDRIVER Driver, _Inout_ PWDFDEVICE_INIT DeviceInit)
{
    NTSTATUS status;
    WDF_OBJECT_ATTRIBUTES devAttrs;
    WDFDEVICE device;
    PDEVICE_CONTEXT devCtx;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDF_WMI_PROVIDER_CONFIG providerConfig;
    WDFWMIPROVIDER wmiProvider;
    DECLARE_CONST_UNICODE_STRING(symLink, L"\\DosDevices\\DroidVmThermal");
    UNICODE_STRING cbName;
    OBJECT_ATTRIBUTES oa;
    ULONG zone;

    UNREFERENCED_PARAMETER(Driver);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&devAttrs, DEVICE_CONTEXT);
    devAttrs.EvtCleanupCallback = ThermalEvtDeviceCleanup;

    status = WdfDeviceCreate(&DeviceInit, &devAttrs, &device);
    if (!NT_SUCCESS(status))
    {
        return status;
    }

    devCtx = GetDeviceContext(device);
    devCtx->CallbackObject = NULL;

    RtlInitUnicodeString(&cbName, L"\\Callback\\DroidVmThermal");
    InitializeObjectAttributes(&oa, &cbName, OBJ_CASE_INSENSITIVE | OBJ_PERMANENT, NULL, NULL);
    (VOID) ExCreateCallback(&devCtx->CallbackObject, &oa, TRUE, TRUE);

    (VOID) WdfDeviceCreateSymbolicLink(device, &symLink);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    queueConfig.EvtIoDeviceControl = ThermalEvtIoDeviceControl;
    status = WdfIoQueueCreate(device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status))
    {
        return status;
    }

    WDF_WMI_PROVIDER_CONFIG_INIT(&providerConfig, &MSAcpi_ThermalZoneTemperature_GUID);
    providerConfig.MinInstanceBufferSize = sizeof(MSACPI_THERMAL_ZONE_TEMPERATURE);

    status = WdfWmiProviderCreate(device, &providerConfig, WDF_NO_OBJECT_ATTRIBUTES, &wmiProvider);
    if (!NT_SUCCESS(status))
    {
        return status;
    }

    for (zone = 0; zone < 2; zone++)
    {
        WDF_WMI_INSTANCE_CONFIG instConfig;
        WDF_OBJECT_ATTRIBUTES instAttrs;
        WDFWMIINSTANCE wmiInst;
        PTHERMAL_WMI_CONTEXT wmiCtx;

        WDF_WMI_INSTANCE_CONFIG_INIT_PROVIDER(&instConfig, wmiProvider);
        instConfig.Register = TRUE;
        instConfig.EvtWmiInstanceQueryInstance = ThermalEvtWmiQueryInstance;

        WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&instAttrs, THERMAL_WMI_CONTEXT);

        status = WdfWmiInstanceCreate(device, &instConfig, &instAttrs, &wmiInst);
        if (!NT_SUCCESS(status))
        {
            return status;
        }
        wmiCtx = GetThermalWmiContext(wmiInst);
        wmiCtx->ZoneId = zone;
    }

    return STATUS_SUCCESS;
}

NTSTATUS DriverEntry(_In_ PDRIVER_OBJECT DriverObject, _In_ PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, ThermalEvtDeviceAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
