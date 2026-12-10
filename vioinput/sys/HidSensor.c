/*
 * Motion sensor (3D Accelerometer & 3D Gyrometer) HID functionality
 *
 * Exposes virtio-input devices carrying INPUT_PROP_ACCELEROMETER (e.g.
 * crosvm / DroidVM Motion Sensors) as standard USB HID Sensor collections
 * (Usage Page 0x20: Accelerometer 3D 0x73 and Gyrometer 3D 0x76) so the
 * Windows inbox SensorsHidClassDriver.dll binds natively.
 */

#include "precomp.h"
#include "vioinput.h"
#include "Hid.h"

#if defined(EVENT_TRACING)
#include "HidSensor.tmh"
#endif

// USB HID Usage Page: Sensor (HUTRR39b)
#ifndef HID_USAGE_PAGE_SENSOR
#define HID_USAGE_PAGE_SENSOR 0x20
#endif

// Sensor Types
#define HID_USAGE_SENSOR_TYPE_MOTION_ACCELEROMETER_3D               0x73
#define HID_USAGE_SENSOR_TYPE_MOTION_GYROMETER_3D                   0x76

// Sensor State & Event (NAry)
#define HID_USAGE_SENSOR_STATE                                      0x0201
#define HID_USAGE_SENSOR_STATE_UNKNOWN_SEL                          0x0800
#define HID_USAGE_SENSOR_STATE_READY_SEL                            0x0801
#define HID_USAGE_SENSOR_STATE_NOT_AVAILABLE_SEL                    0x0802
#define HID_USAGE_SENSOR_STATE_NO_DATA_SEL                          0x0803
#define HID_USAGE_SENSOR_STATE_INITIALIZING_SEL                     0x0804
#define HID_USAGE_SENSOR_STATE_ACCESS_DENIED_SEL                    0x0805
#define HID_USAGE_SENSOR_STATE_ERROR_SEL                            0x0806

#define HID_USAGE_SENSOR_STATE_READY_ENUM                           0x02

#define HID_USAGE_SENSOR_EVENT                                      0x0202
#define HID_USAGE_SENSOR_EVENT_UNKNOWN_SEL                          0x0810
#define HID_USAGE_SENSOR_EVENT_STATE_CHANGED_SEL                    0x0811
#define HID_USAGE_SENSOR_EVENT_PROPERTY_CHANGED_SEL                 0x0812
#define HID_USAGE_SENSOR_EVENT_DATA_UPDATED_SEL                     0x0813
#define HID_USAGE_SENSOR_EVENT_POLL_RESPONSE_SEL                    0x0814
#define HID_USAGE_SENSOR_EVENT_CHANGE_SENSITIVITY_SEL               0x0815

#define HID_USAGE_SENSOR_EVENT_DATA_UPDATED_ENUM                    0x04
#define HID_USAGE_SENSOR_EVENT_POLL_RESPONSE_ENUM                   0x05

// Sensor Properties
#define HID_USAGE_SENSOR_PROPERTY_MINIMUM_REPORT_INTERVAL           0x0304
#define HID_USAGE_SENSOR_PROPERTY_SENSOR_CONNECTION_TYPE            0x0309
#define HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_PC_INTEGRATED_SEL 0x0830
#define HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_PC_ATTACHED_SEL   0x0831
#define HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_PC_EXTERNAL_SEL   0x0832
#define HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_INTEGRATED_ENUM   0x01

#define HID_USAGE_SENSOR_PROPERTY_REPORT_INTERVAL                   0x030E

#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE                   0x0316
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_SEL     0x0840
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_SEL    0x0841
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_THRESH_EVENTS_SEL 0x0842
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_WK_SEL  0x0843
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_WK_SEL 0x0844
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_THRESH_WK_SEL     0x0845
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_ENUM    0x01
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_ENUM   0x02
#define HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_WK_ENUM 0x04

#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE                       0x0319
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_UNDEFINED_SEL         0x0850
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D0_FULL_POWER_SEL     0x0851
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D1_LOW_POWER_SEL      0x0852
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D2_STANDBY_WAKE_SEL   0x0853
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D3_SLEEP_WAKE_SEL     0x0854
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D4_POWER_OFF_SEL      0x0855
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D0_FULL_POWER_ENUM    0x02
#define HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D4_POWER_OFF_ENUM     0x06

// Motion Data Fields & Modifiers
#define HID_USAGE_SENSOR_DATA_MOD_CHANGE_SENSITIVITY_ABS            0x1000
#define HID_USAGE_SENSOR_DATA_MOD_MAX                               0x2000
#define HID_USAGE_SENSOR_DATA_MOD_MIN                               0x3000

#define HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION                   0x0452
#define HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION_X_AXIS            0x0453
#define HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION_Y_AXIS            0x0454
#define HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION_Z_AXIS            0x0455

#define HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY               0x0456
#define HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY_X_AXIS        0x0457
#define HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY_Y_AXIS        0x0458
#define HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY_Z_AXIS        0x0459

// Unit Exponent: 0x0D = -3 in 4-bit signed two's complement (10^-3)
#define HID_UNIT_EXPONENT_MINUS_3                                   0x0D

// Ranges in milli-units (10^-3 G for Accel, 10^-3 deg/s for Gyro)
#define ACCEL_RANGE_MG                                              16000
#define GYRO_RANGE_MDEG_S                                           2048000

#define SENSOR_DEFAULT_REPORT_INTERVAL_MS                           16
#define SENSOR_MIN_REPORT_INTERVAL_MS                               10

#define HID_DATA_FLAG_ARRAY                                         0x00

#pragma pack(push, 1)
typedef struct _SENSOR_ACCEL_FEATURE_REPORT
{
    UCHAR uReportID;
    UCHAR uConnectionType;
    UCHAR uReportingState;
    UCHAR uPowerState;
    UCHAR uSensorState;
    ULONG uReportInterval;
    ULONG uMinReportInterval;
    USHORT uChangeSensitivityAbs;
    SHORT sRangeMax;
    SHORT sRangeMin;
} SENSOR_ACCEL_FEATURE_REPORT, *PSENSOR_ACCEL_FEATURE_REPORT;

typedef struct _SENSOR_ACCEL_INPUT_REPORT
{
    UCHAR uReportID;
    UCHAR uSensorState;
    UCHAR uSensorEvent;
    SHORT sX;
    SHORT sY;
    SHORT sZ;
} SENSOR_ACCEL_INPUT_REPORT, *PSENSOR_ACCEL_INPUT_REPORT;

typedef struct _SENSOR_GYRO_FEATURE_REPORT
{
    UCHAR uReportID;
    UCHAR uConnectionType;
    UCHAR uReportingState;
    UCHAR uPowerState;
    UCHAR uSensorState;
    ULONG uReportInterval;
    ULONG uMinReportInterval;
    LONG lChangeSensitivityAbs;
    LONG lRangeMax;
    LONG lRangeMin;
} SENSOR_GYRO_FEATURE_REPORT, *PSENSOR_GYRO_FEATURE_REPORT;

typedef struct _SENSOR_GYRO_INPUT_REPORT
{
    UCHAR uReportID;
    UCHAR uSensorState;
    UCHAR uSensorEvent;
    LONG lX;
    LONG lY;
    LONG lZ;
} SENSOR_GYRO_INPUT_REPORT, *PSENSOR_GYRO_INPUT_REPORT;
#pragma pack(pop)

typedef enum _SENSOR_KIND
{
    SensorKindAccel = 0,
    SensorKindGyro = 1,
} SENSOR_KIND;

typedef struct _tagInputClassSensor
{
    INPUT_CLASS_COMMON Common;
    SENSOR_KIND Kind;
    KSPIN_LOCK Lock;
    LONG lResX;
    LONG lResY;
    LONG lResZ;
    BOOLEAN bSamplePending;
    BOOLEAN bHasReported;
    ULONGLONG ullLastReportTime;
    union {
        SENSOR_ACCEL_FEATURE_REPORT Accel;
        SENSOR_GYRO_FEATURE_REPORT Gyro;
    } Feature;
} INPUT_CLASS_SENSOR, *PINPUT_CLASS_SENSOR;

static VOID ClearInputCfgBit(PVIRTIO_INPUT_CFG_DATA pData, ULONG bit)
{
    if (pData->size > (bit / 8))
    {
        pData->u.bitmap[bit / 8] &= (UCHAR) ~(1U << (bit % 8));
    }
}

static LONG GetAxisResolutionOrDefault(PINPUT_DEVICE pContext, ULONG uAbsAxis, LONG lDefaultRes)
{
    struct virtio_input_absinfo absInfo;
    GetAbsAxisInfo(pContext, uAbsAxis, &absInfo);
    if ((LONG)absInfo.res > 0)
    {
        return (LONG)absInfo.res;
    }
    return lDefaultRes;
}

static LONG ScaleToMilliUnits(LONG lRaw, LONG lRes, LONG lMinClamp, LONG lMaxClamp)
{
    LONGLONG llScaled;

    if (lRes <= 0)
    {
        lRes = 1;
    }

    llScaled = ((LONGLONG)lRaw * 1000LL);
    if (llScaled >= 0)
    {
        llScaled = (llScaled + (lRes / 2)) / lRes;
    }
    else
    {
        llScaled = (llScaled - (lRes / 2)) / lRes;
    }

    if (llScaled < lMinClamp)
    {
        return lMinClamp;
    }
    if (llScaled > lMaxClamp)
    {
        return lMaxClamp;
    }
    return (LONG)llScaled;
}

static VOID AppendSensorCommonFeatureItems(PDYNAMIC_ARRAY pHidDesc)
{
    // Reset Unit Exponent to 0 so subsequent collections do not inherit -3
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, 0);

    // Connection Type (1..3)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_SENSOR_CONNECTION_TYPE);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 1);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 3);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 8);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_LOGICAL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_PC_INTEGRATED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_PC_ATTACHED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_PC_EXTERNAL_SEL);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_ARRAY);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    // Reporting State (1..6)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 1);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 6);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 8);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_LOGICAL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_THRESH_EVENTS_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_WK_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_WK_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_THRESH_WK_SEL);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_ARRAY);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    // Power State (1..6)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 1);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 6);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 8);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_LOGICAL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE_UNDEFINED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D0_FULL_POWER_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D1_LOW_POWER_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D2_STANDBY_WAKE_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D3_SLEEP_WAKE_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D4_POWER_OFF_SEL);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_ARRAY);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    // Sensor State (1..7)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 1);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 7);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 8);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_LOGICAL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_UNKNOWN_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_READY_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_NOT_AVAILABLE_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_NO_DATA_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_INITIALIZING_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_ACCESS_DENIED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_ERROR_SEL);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_ARRAY);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    // Report Interval (ms, 32-bit)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_REPORT_INTERVAL);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 0);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 0x7FFFFFFF);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 32);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, 0);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Minimum Report Interval (ms, 32-bit, must be non-zero for Windows)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_PROPERTY_MINIMUM_REPORT_INTERVAL);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 0);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 0x7FFFFFFF);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 32);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, 0);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);
}

static VOID AppendSensorCommonInputHeader(PDYNAMIC_ARRAY pHidDesc)
{
    // Input Report: Sensor State (1..7)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 1);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 7);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 8);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, 0);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_LOGICAL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_UNKNOWN_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_READY_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_NOT_AVAILABLE_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_NO_DATA_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_INITIALIZING_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_ACCESS_DENIED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_STATE_ERROR_SEL);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_ARRAY);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    // Input Report: Sensor Event (1..6)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 1);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 6);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 8);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_LOGICAL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT_UNKNOWN_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT_STATE_CHANGED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT_PROPERTY_CHANGED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT_DATA_UPDATED_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT_POLL_RESPONSE_SEL);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_EVENT_CHANGE_SENSITIVITY_SEL);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_ARRAY);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);
}

static NTSTATUS HIDSensorGetFeature(PINPUT_CLASS_COMMON pClass, PHID_XFER_PACKET pFeaturePkt)
{
    PINPUT_CLASS_SENSOR pSensor = (PINPUT_CLASS_SENSOR)pClass;
    UCHAR uReportID = pFeaturePkt->reportId;
    KIRQL oldIrql;

    if (pFeaturePkt->reportBuffer == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (uReportID == 0 && pFeaturePkt->reportBufferLen > 0)
    {
        uReportID = ((PUCHAR)pFeaturePkt->reportBuffer)[0];
    }

    if (uReportID != pClass->uReportID)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (pSensor->Kind == SensorKindAccel)
    {
        SENSOR_ACCEL_FEATURE_REPORT featureCopy;

        if (pFeaturePkt->reportBufferLen < sizeof(SENSOR_ACCEL_FEATURE_REPORT))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
        featureCopy = pSensor->Feature.Accel;
        KeReleaseSpinLock(&pSensor->Lock, oldIrql);

        RtlCopyMemory(pFeaturePkt->reportBuffer, &featureCopy, sizeof(SENSOR_ACCEL_FEATURE_REPORT));
        pFeaturePkt->reportBufferLen = sizeof(SENSOR_ACCEL_FEATURE_REPORT);
        return STATUS_SUCCESS;
    }
    else
    {
        SENSOR_GYRO_FEATURE_REPORT featureCopy;

        if (pFeaturePkt->reportBufferLen < sizeof(SENSOR_GYRO_FEATURE_REPORT))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
        featureCopy = pSensor->Feature.Gyro;
        KeReleaseSpinLock(&pSensor->Lock, oldIrql);

        RtlCopyMemory(pFeaturePkt->reportBuffer, &featureCopy, sizeof(SENSOR_GYRO_FEATURE_REPORT));
        pFeaturePkt->reportBufferLen = sizeof(SENSOR_GYRO_FEATURE_REPORT);
        return STATUS_SUCCESS;
    }
}

static NTSTATUS HIDSensorSetFeature(PINPUT_CLASS_COMMON pClass, PHID_XFER_PACKET pFeaturePkt)
{
    PINPUT_CLASS_SENSOR pSensor = (PINPUT_CLASS_SENSOR)pClass;
    UCHAR uReportID = pFeaturePkt->reportId;
    KIRQL oldIrql;

    if (pFeaturePkt->reportBuffer == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (uReportID == 0 && pFeaturePkt->reportBufferLen > 0)
    {
        uReportID = ((PUCHAR)pFeaturePkt->reportBuffer)[0];
    }

    if (uReportID != pClass->uReportID)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (pSensor->Kind == SensorKindAccel)
    {
        SENSOR_ACCEL_FEATURE_REPORT inCopy;

        if (pFeaturePkt->reportBufferLen < sizeof(SENSOR_ACCEL_FEATURE_REPORT))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        RtlCopyMemory(&inCopy, pFeaturePkt->reportBuffer, sizeof(SENSOR_ACCEL_FEATURE_REPORT));

        KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
        if (inCopy.uReportingState >= 1 && inCopy.uReportingState <= 6)
        {
            pSensor->Feature.Accel.uReportingState = inCopy.uReportingState;
        }
        if (inCopy.uPowerState >= 1 && inCopy.uPowerState <= 6)
        {
            pSensor->Feature.Accel.uPowerState = inCopy.uPowerState;
        }
        if (inCopy.uReportInterval == 0)
        {
            pSensor->Feature.Accel.uReportInterval = SENSOR_DEFAULT_REPORT_INTERVAL_MS;
        }
        else if (inCopy.uReportInterval < SENSOR_MIN_REPORT_INTERVAL_MS)
        {
            pSensor->Feature.Accel.uReportInterval = SENSOR_MIN_REPORT_INTERVAL_MS;
        }
        else
        {
            pSensor->Feature.Accel.uReportInterval = inCopy.uReportInterval;
        }
        pSensor->Feature.Accel.uChangeSensitivityAbs = inCopy.uChangeSensitivityAbs;
        pSensor->bHasReported = FALSE;
        KeReleaseSpinLock(&pSensor->Lock, oldIrql);
        return STATUS_SUCCESS;
    }
    else
    {
        SENSOR_GYRO_FEATURE_REPORT inCopy;

        if (pFeaturePkt->reportBufferLen < sizeof(SENSOR_GYRO_FEATURE_REPORT))
        {
            return STATUS_BUFFER_TOO_SMALL;
        }
        RtlCopyMemory(&inCopy, pFeaturePkt->reportBuffer, sizeof(SENSOR_GYRO_FEATURE_REPORT));

        KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
        if (inCopy.uReportingState >= 1 && inCopy.uReportingState <= 6)
        {
            pSensor->Feature.Gyro.uReportingState = inCopy.uReportingState;
        }
        if (inCopy.uPowerState >= 1 && inCopy.uPowerState <= 6)
        {
            pSensor->Feature.Gyro.uPowerState = inCopy.uPowerState;
        }
        if (inCopy.uReportInterval == 0)
        {
            pSensor->Feature.Gyro.uReportInterval = SENSOR_DEFAULT_REPORT_INTERVAL_MS;
        }
        else if (inCopy.uReportInterval < SENSOR_MIN_REPORT_INTERVAL_MS)
        {
            pSensor->Feature.Gyro.uReportInterval = SENSOR_MIN_REPORT_INTERVAL_MS;
        }
        else
        {
            pSensor->Feature.Gyro.uReportInterval = inCopy.uReportInterval;
        }
        pSensor->Feature.Gyro.lChangeSensitivityAbs = inCopy.lChangeSensitivityAbs;
        pSensor->bHasReported = FALSE;
        KeReleaseSpinLock(&pSensor->Lock, oldIrql);
        return STATUS_SUCCESS;
    }
}

static NTSTATUS HIDSensorGetInputReport(PINPUT_CLASS_COMMON pClass, PHID_XFER_PACKET pInputPkt)
{
    PINPUT_CLASS_SENSOR pSensor = (PINPUT_CLASS_SENSOR)pClass;
    UCHAR uReportID = pInputPkt->reportId;
    UCHAR reportCopy[sizeof(SENSOR_GYRO_INPUT_REPORT)];
    SIZE_T cbSize = pClass->cbHidReportSize;
    KIRQL oldIrql;

    if (pInputPkt->reportBuffer == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    if (uReportID == 0 && pInputPkt->reportBufferLen > 0)
    {
        uReportID = ((PUCHAR)pInputPkt->reportBuffer)[0];
    }

    if (uReportID != pClass->uReportID)
    {
        return STATUS_NOT_IMPLEMENTED;
    }

    if (pInputPkt->reportBufferLen < cbSize || cbSize > sizeof(reportCopy))
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
    RtlCopyMemory(reportCopy, pClass->pHidReport, cbSize);
    KeReleaseSpinLock(&pSensor->Lock, oldIrql);

    reportCopy[0] = pClass->uReportID;
    reportCopy[1] = HID_USAGE_SENSOR_STATE_READY_ENUM;
    reportCopy[2] = HID_USAGE_SENSOR_EVENT_POLL_RESPONSE_ENUM;
    RtlCopyMemory(pInputPkt->reportBuffer, reportCopy, cbSize);
    pInputPkt->reportBufferLen = (ULONG)cbSize;
    return STATUS_SUCCESS;
}

static NTSTATUS HIDSensorEventToCollect(PINPUT_CLASS_COMMON pClass, PVIRTIO_INPUT_EVENT pEvent)
{
    PINPUT_CLASS_SENSOR pSensor = (PINPUT_CLASS_SENSOR)pClass;
    UCHAR uReportingState;
    UCHAR uPowerState;
    ULONG uIntervalMs;
    ULONGLONG ullNow;
    KIRQL oldIrql;

    UNREFERENCED_PARAMETER(pEvent);

    KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
    if (!pSensor->bSamplePending)
    {
        KeReleaseSpinLock(&pSensor->Lock, oldIrql);
        return STATUS_SUCCESS;
    }
    pSensor->bSamplePending = FALSE;

    if (pSensor->Kind == SensorKindAccel)
    {
        uReportingState = pSensor->Feature.Accel.uReportingState;
        uPowerState = pSensor->Feature.Accel.uPowerState;
        uIntervalMs = pSensor->Feature.Accel.uReportInterval;
    }
    else
    {
        uReportingState = pSensor->Feature.Gyro.uReportingState;
        uPowerState = pSensor->Feature.Gyro.uPowerState;
        uIntervalMs = pSensor->Feature.Gyro.uReportInterval;
    }

    if (uReportingState == HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_ENUM ||
        uReportingState == HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_NO_EVENTS_WK_ENUM ||
        uPowerState == HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D4_POWER_OFF_ENUM)
    {
        KeReleaseSpinLock(&pSensor->Lock, oldIrql);
        return STATUS_SUCCESS;
    }

    ullNow = KeQueryInterruptTime();
    if (!pSensor->bHasReported || uIntervalMs == 0 ||
        (ullNow - pSensor->ullLastReportTime) >= ((ULONGLONG)uIntervalMs * 10000ULL))
    {
        pSensor->ullLastReportTime = ullNow;
        pSensor->bHasReported = TRUE;
        pClass->bDirty = TRUE;
    }
    KeReleaseSpinLock(&pSensor->Lock, oldIrql);

    return STATUS_SUCCESS;
}

static NTSTATUS HIDSensorEventToReport(PINPUT_CLASS_COMMON pClass, PVIRTIO_INPUT_EVENT pEvent)
{
    PINPUT_CLASS_SENSOR pSensor = (PINPUT_CLASS_SENSOR)pClass;
    KIRQL oldIrql;

    if (pEvent->type != EV_ABS)
    {
        return STATUS_SUCCESS;
    }

    KeAcquireSpinLock(&pSensor->Lock, &oldIrql);
    if (pSensor->Kind == SensorKindAccel)
    {
        PSENSOR_ACCEL_INPUT_REPORT pRep = (PSENSOR_ACCEL_INPUT_REPORT)pClass->pHidReport;
        LONG lRaw = (LONG)pEvent->value;

        switch (pEvent->code)
        {
            case ABS_X:
                pRep->sX = (SHORT)ScaleToMilliUnits(lRaw, pSensor->lResX, -ACCEL_RANGE_MG, ACCEL_RANGE_MG);
                break;
            case ABS_Y:
                pRep->sY = (SHORT)ScaleToMilliUnits(lRaw, pSensor->lResY, -ACCEL_RANGE_MG, ACCEL_RANGE_MG);
                break;
            case ABS_Z:
                pRep->sZ = (SHORT)ScaleToMilliUnits(lRaw, pSensor->lResZ, -ACCEL_RANGE_MG, ACCEL_RANGE_MG);
                break;
            default:
                KeReleaseSpinLock(&pSensor->Lock, oldIrql);
                return STATUS_SUCCESS;
        }
        pRep->uReportID = pClass->uReportID;
        pRep->uSensorState = HID_USAGE_SENSOR_STATE_READY_ENUM;
        pRep->uSensorEvent = HID_USAGE_SENSOR_EVENT_DATA_UPDATED_ENUM;
        pSensor->bSamplePending = TRUE;
    }
    else
    {
        PSENSOR_GYRO_INPUT_REPORT pRep = (PSENSOR_GYRO_INPUT_REPORT)pClass->pHidReport;
        LONG lRaw = (LONG)pEvent->value;

        switch (pEvent->code)
        {
            case ABS_RX:
                pRep->lX = ScaleToMilliUnits(lRaw, pSensor->lResX, -GYRO_RANGE_MDEG_S, GYRO_RANGE_MDEG_S);
                break;
            case ABS_RY:
                pRep->lY = ScaleToMilliUnits(lRaw, pSensor->lResY, -GYRO_RANGE_MDEG_S, GYRO_RANGE_MDEG_S);
                break;
            case ABS_RZ:
                pRep->lZ = ScaleToMilliUnits(lRaw, pSensor->lResZ, -GYRO_RANGE_MDEG_S, GYRO_RANGE_MDEG_S);
                break;
            default:
                KeReleaseSpinLock(&pSensor->Lock, oldIrql);
                return STATUS_SUCCESS;
        }
        pRep->uReportID = pClass->uReportID;
        pRep->uSensorState = HID_USAGE_SENSOR_STATE_READY_ENUM;
        pRep->uSensorEvent = HID_USAGE_SENSOR_EVENT_DATA_UPDATED_ENUM;
        pSensor->bSamplePending = TRUE;
    }
    KeReleaseSpinLock(&pSensor->Lock, oldIrql);

    return STATUS_SUCCESS;
}

static NTSTATUS HIDSensorProbeAccel(PINPUT_DEVICE pContext, PDYNAMIC_ARRAY pHidDesc)
{
    PINPUT_CLASS_SENSOR pSensor;
    PSENSOR_ACCEL_INPUT_REPORT pInitRep;
    NTSTATUS status;

    pSensor = (PINPUT_CLASS_SENSOR)VIOInputAlloc(sizeof(INPUT_CLASS_SENSOR));
    if (!pSensor)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    pSensor->Kind = SensorKindAccel;
    KeInitializeSpinLock(&pSensor->Lock);
    pSensor->Common.uReportID = (UCHAR)(pContext->uNumOfClasses + 1);
    pSensor->Common.cbHidReportSize = sizeof(SENSOR_ACCEL_INPUT_REPORT);
    pSensor->Common.GetFeatureFunc = HIDSensorGetFeature;
    pSensor->Common.SetFeatureFunc = HIDSensorSetFeature;
    pSensor->Common.GetInputReportFunc = HIDSensorGetInputReport;
    pSensor->Common.EventToCollectFunc = HIDSensorEventToCollect;
    pSensor->Common.EventToReportFunc = HIDSensorEventToReport;

    pSensor->lResX = GetAxisResolutionOrDefault(pContext, ABS_X, 256);
    pSensor->lResY = GetAxisResolutionOrDefault(pContext, ABS_Y, 256);
    pSensor->lResZ = GetAxisResolutionOrDefault(pContext, ABS_Z, 256);

    pSensor->Feature.Accel.uReportID = pSensor->Common.uReportID;
    pSensor->Feature.Accel.uConnectionType = HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_INTEGRATED_ENUM;
    pSensor->Feature.Accel.uReportingState = HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_ENUM;
    pSensor->Feature.Accel.uPowerState = HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D0_FULL_POWER_ENUM;
    pSensor->Feature.Accel.uSensorState = HID_USAGE_SENSOR_STATE_READY_ENUM;
    pSensor->Feature.Accel.uReportInterval = SENSOR_DEFAULT_REPORT_INTERVAL_MS;
    pSensor->Feature.Accel.uMinReportInterval = SENSOR_MIN_REPORT_INTERVAL_MS;
    pSensor->Feature.Accel.uChangeSensitivityAbs = 0;
    pSensor->Feature.Accel.sRangeMax = ACCEL_RANGE_MG;
    pSensor->Feature.Accel.sRangeMin = -ACCEL_RANGE_MG;

    // Top-level Physical Collection: 3D Accelerometer (0x20:0x73)
    HIDAppend2(pHidDesc, HID_TAG_USAGE_PAGE, HID_USAGE_PAGE_SENSOR);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_TYPE_MOTION_ACCELEROMETER_3D);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_PHYSICAL);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_ID, pSensor->Common.uReportID);

    AppendSensorCommonFeatureItems(pHidDesc);

    // Change Sensitivity Absolute (16-bit, mG)
    HIDAppend2(pHidDesc,
               HID_TAG_USAGE,
               HID_USAGE_SENSOR_DATA_MOD_CHANGE_SENSITIVITY_ABS | HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 0);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, 32767);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 16);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Range Maximum (16-bit signed, mG)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOD_MAX | HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, -ACCEL_RANGE_MG);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, ACCEL_RANGE_MG);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 16);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Range Minimum (16-bit signed, mG)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOD_MIN | HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, -ACCEL_RANGE_MG);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, ACCEL_RANGE_MG);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 16);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Input Report
    AppendSensorCommonInputHeader(pHidDesc);

    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, -ACCEL_RANGE_MG);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, ACCEL_RANGE_MG);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 16);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);

    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION_X_AXIS);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_VARIABLE);

    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION_Y_AXIS);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_VARIABLE);

    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOTION_ACCELERATION_Z_AXIS);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_VARIABLE);

    // Reset global Unit Exponent back to 0 so it never leaks to later collections
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, 0);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    status = RegisterClass(pContext, &pSensor->Common);
    if (!NT_SUCCESS(status))
    {
        VIOInputFree(&pSensor);
        return status;
    }

    pInitRep = (PSENSOR_ACCEL_INPUT_REPORT)pSensor->Common.pHidReport;
    pInitRep->uReportID = pSensor->Common.uReportID;
    pInitRep->uSensorState = HID_USAGE_SENSOR_STATE_READY_ENUM;
    pInitRep->uSensorEvent = HID_USAGE_SENSOR_EVENT_POLL_RESPONSE_ENUM;
    pInitRep->sZ = -1000; // Default -1.0 G resting flat until first host sample arrives

    return STATUS_SUCCESS;
}

static NTSTATUS HIDSensorProbeGyro(PINPUT_DEVICE pContext, PDYNAMIC_ARRAY pHidDesc)
{
    PINPUT_CLASS_SENSOR pSensor;
    PSENSOR_GYRO_INPUT_REPORT pInitRep;
    NTSTATUS status;

    pSensor = (PINPUT_CLASS_SENSOR)VIOInputAlloc(sizeof(INPUT_CLASS_SENSOR));
    if (!pSensor)
    {
        return STATUS_INSUFFICIENT_RESOURCES;
    }

    pSensor->Kind = SensorKindGyro;
    KeInitializeSpinLock(&pSensor->Lock);
    pSensor->Common.uReportID = (UCHAR)(pContext->uNumOfClasses + 1);
    pSensor->Common.cbHidReportSize = sizeof(SENSOR_GYRO_INPUT_REPORT);
    pSensor->Common.GetFeatureFunc = HIDSensorGetFeature;
    pSensor->Common.SetFeatureFunc = HIDSensorSetFeature;
    pSensor->Common.GetInputReportFunc = HIDSensorGetInputReport;
    pSensor->Common.EventToCollectFunc = HIDSensorEventToCollect;
    pSensor->Common.EventToReportFunc = HIDSensorEventToReport;

    pSensor->lResX = GetAxisResolutionOrDefault(pContext, ABS_RX, 16);
    pSensor->lResY = GetAxisResolutionOrDefault(pContext, ABS_RY, 16);
    pSensor->lResZ = GetAxisResolutionOrDefault(pContext, ABS_RZ, 16);

    pSensor->Feature.Gyro.uReportID = pSensor->Common.uReportID;
    pSensor->Feature.Gyro.uConnectionType = HID_USAGE_SENSOR_PROPERTY_CONNECTION_TYPE_INTEGRATED_ENUM;
    pSensor->Feature.Gyro.uReportingState = HID_USAGE_SENSOR_PROPERTY_REPORTING_STATE_ALL_EVENTS_ENUM;
    pSensor->Feature.Gyro.uPowerState = HID_USAGE_SENSOR_PROPERTY_POWER_STATE_D0_FULL_POWER_ENUM;
    pSensor->Feature.Gyro.uSensorState = HID_USAGE_SENSOR_STATE_READY_ENUM;
    pSensor->Feature.Gyro.uReportInterval = SENSOR_DEFAULT_REPORT_INTERVAL_MS;
    pSensor->Feature.Gyro.uMinReportInterval = SENSOR_MIN_REPORT_INTERVAL_MS;
    pSensor->Feature.Gyro.lChangeSensitivityAbs = 0;
    pSensor->Feature.Gyro.lRangeMax = GYRO_RANGE_MDEG_S;
    pSensor->Feature.Gyro.lRangeMin = -GYRO_RANGE_MDEG_S;

    // Top-level Physical Collection: 3D Gyrometer (0x20:0x76)
    HIDAppend2(pHidDesc, HID_TAG_USAGE_PAGE, HID_USAGE_PAGE_SENSOR);
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_TYPE_MOTION_GYROMETER_3D);
    HIDAppend2(pHidDesc, HID_TAG_COLLECTION, HID_COLLECTION_PHYSICAL);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_ID, pSensor->Common.uReportID);

    AppendSensorCommonFeatureItems(pHidDesc);

    // Change Sensitivity Absolute (32-bit, mdeg/s)
    HIDAppend2(pHidDesc,
               HID_TAG_USAGE,
               HID_USAGE_SENSOR_DATA_MOD_CHANGE_SENSITIVITY_ABS | HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, 0);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 32);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Range Maximum (32-bit signed, mdeg/s)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOD_MAX | HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, -GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 32);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Range Minimum (32-bit signed, mdeg/s)
    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOD_MIN | HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, -GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 32);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);
    HIDAppend2(pHidDesc, HID_TAG_FEATURE, HID_DATA_FLAG_VARIABLE);

    // Input Report
    AppendSensorCommonInputHeader(pHidDesc);

    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MINIMUM, -GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_LOGICAL_MAXIMUM, GYRO_RANGE_MDEG_S);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_SIZE, 32);
    HIDAppend2(pHidDesc, HID_TAG_REPORT_COUNT, 1);
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, HID_UNIT_EXPONENT_MINUS_3);

    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY_X_AXIS);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_VARIABLE);

    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY_Y_AXIS);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_VARIABLE);

    HIDAppend2(pHidDesc, HID_TAG_USAGE, HID_USAGE_SENSOR_DATA_MOTION_ANGULAR_VELOCITY_Z_AXIS);
    HIDAppend2(pHidDesc, HID_TAG_INPUT, HID_DATA_FLAG_VARIABLE);

    // Reset global Unit Exponent back to 0 so it never leaks to later collections
    HIDAppend2(pHidDesc, HID_TAG_UNIT_EXPONENT, 0);
    HIDAppend1(pHidDesc, HID_TAG_END_COLLECTION);

    status = RegisterClass(pContext, &pSensor->Common);
    if (!NT_SUCCESS(status))
    {
        VIOInputFree(&pSensor);
        return status;
    }

    pInitRep = (PSENSOR_GYRO_INPUT_REPORT)pSensor->Common.pHidReport;
    pInitRep->uReportID = pSensor->Common.uReportID;
    pInitRep->uSensorState = HID_USAGE_SENSOR_STATE_READY_ENUM;
    pInitRep->uSensorEvent = HID_USAGE_SENSOR_EVENT_POLL_RESPONSE_ENUM;

    return STATUS_SUCCESS;
}

NTSTATUS
HIDSensorProbe(PINPUT_DEVICE pContext, PDYNAMIC_ARRAY pHidDesc, PVIRTIO_INPUT_CFG_DATA pAxes)
{
    NTSTATUS status = STATUS_SUCCESS;

    TraceEvents(TRACE_LEVEL_INFORMATION, DBG_INIT, "--> %s\n", __FUNCTION__);

    if (InputCfgDataHasBit(pAxes, ABS_X) && InputCfgDataHasBit(pAxes, ABS_Y) && InputCfgDataHasBit(pAxes, ABS_Z))
    {
        status = HIDSensorProbeAccel(pContext, pHidDesc);
        if (!NT_SUCCESS(status))
        {
            goto Exit;
        }
        ClearInputCfgBit(pAxes, ABS_X);
        ClearInputCfgBit(pAxes, ABS_Y);
        ClearInputCfgBit(pAxes, ABS_Z);
    }

    if (InputCfgDataHasBit(pAxes, ABS_RX) && InputCfgDataHasBit(pAxes, ABS_RY) && InputCfgDataHasBit(pAxes, ABS_RZ))
    {
        status = HIDSensorProbeGyro(pContext, pHidDesc);
        if (!NT_SUCCESS(status))
        {
            goto Exit;
        }
        ClearInputCfgBit(pAxes, ABS_RX);
        ClearInputCfgBit(pAxes, ABS_RY);
        ClearInputCfgBit(pAxes, ABS_RZ);
    }

    // Clear magnetometer hat axes (if advertised on motion devices) so they do not
    // trigger spurious joystick/tablet probes.
    ClearInputCfgBit(pAxes, ABS_HAT0X);
    ClearInputCfgBit(pAxes, ABS_HAT0Y);
    ClearInputCfgBit(pAxes, ABS_HAT1X);
    ClearInputCfgBit(pAxes, ABS_HAT1Y);

Exit:
    TraceEvents(TRACE_LEVEL_INFORMATION, DBG_INIT, "<-- %s (%08x)\n", __FUNCTION__, status);
    return status;
}
