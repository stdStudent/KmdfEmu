#include <ntddk.h>
#include <wdf.h>
#include <ntstrsafe.h>

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD KmdfHelloWorldEvtDeviceAdd;
EVT_WDF_DEVICE_FILE_CREATE EvtDeviceFileCreate;
EVT_WDF_FILE_CLOSE EvtFileClose;
EVT_WDF_IO_QUEUE_IO_READ EvtIoRead;
EVT_WDF_IO_QUEUE_IO_WRITE EvtIoWrite;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL EvtIoDeviceControl;

// Target directory for redirection (e.g., \??\C:\)
#define TARGET_DIRECTORY L"\\??\\C:\\"

// Device context structure to store per-device data
typedef struct _DEVICE_CONTEXT {
    WDFDEVICE Device;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, DeviceGetContext)

// File context structure to store per-file data
typedef struct _FILE_CONTEXT {
    HANDLE FileHandle;
    UNICODE_STRING FileName;
} FILE_CONTEXT, *PFILE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(FILE_CONTEXT, FileGetContext)

NTSTATUS
DriverEntry(
    _In_ PDRIVER_OBJECT     DriverObject,
    _In_ PUNICODE_STRING    RegistryPath
)
{
    NTSTATUS status = STATUS_SUCCESS;
    WDF_DRIVER_CONFIG config;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "KmdfHelloWorld: DriverEntry\n"));

    WDF_DRIVER_CONFIG_INIT(&config, KmdfHelloWorldEvtDeviceAdd);

    status = WdfDriverCreate(DriverObject,
        RegistryPath,
        WDF_NO_OBJECT_ATTRIBUTES,
        &config,
        WDF_NO_HANDLE
    );
    return status;
}

NTSTATUS
KmdfHelloWorldEvtDeviceAdd(
    _In_    WDFDRIVER       Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
)
{
    UNREFERENCED_PARAMETER(Driver);

    NTSTATUS status;
    WDFDEVICE hDevice;
    WDF_OBJECT_ATTRIBUTES deviceAttributes;
    WDF_FILEOBJECT_CONFIG fileConfig;
    WDF_OBJECT_ATTRIBUTES fileAttributes;
    WDF_IO_QUEUE_CONFIG queueConfig;
    WDFQUEUE queue;
    PDEVICE_CONTEXT deviceContext;
    UNICODE_STRING deviceName;
    UNICODE_STRING symbolicLink;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "KmdfHelloWorld: KmdfHelloWorldEvtDeviceAdd\n"));

    // Set device name
    RtlInitUnicodeString(&deviceName, L"\\Device\\KmdfEmu");
    status = WdfDeviceInitAssignName(DeviceInit, &deviceName);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceInitAssignName failed: 0x%x\n", status));
        return status;
    }

    // Configure file object handling
    WDF_FILEOBJECT_CONFIG_INIT(
        &fileConfig,
        EvtDeviceFileCreate,
        EvtFileClose,
        WDF_NO_EVENT_CALLBACK // Cleanup
    );

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&fileAttributes, FILE_CONTEXT);
    fileAttributes.SynchronizationScope = WdfSynchronizationScopeNone;

    WdfDeviceInitSetFileObjectConfig(
        DeviceInit,
        &fileConfig,
        &fileAttributes
    );

    // Initialize device attributes with context
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&deviceAttributes, DEVICE_CONTEXT);

    // Create the device object
    status = WdfDeviceCreate(&DeviceInit, &deviceAttributes, &hDevice);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceCreate failed: 0x%x\n", status));
        return status;
    }

    deviceContext = DeviceGetContext(hDevice);
    deviceContext->Device = hDevice;

    // Create symbolic link
    RtlInitUnicodeString(&symbolicLink, L"\\DosDevices\\Driver");
    status = WdfDeviceCreateSymbolicLink(hDevice, &symbolicLink);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceCreateSymbolicLink failed: 0x%x\n", status));
        return status;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Symbolic link created: \\DosDevices\\Driver\n"));

    // Configure I/O queue
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchSequential);

    queueConfig.EvtIoRead = EvtIoRead;
    queueConfig.EvtIoWrite = EvtIoWrite;
    queueConfig.EvtIoDeviceControl = EvtIoDeviceControl;

    status = WdfIoQueueCreate(hDevice, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &queue);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfIoQueueCreate failed: 0x%x\n", status));
        return status;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Device initialized successfully\n"));

    return status;
}

VOID
EvtDeviceFileCreate(
    _In_ WDFDEVICE Device,
    _In_ WDFREQUEST Request,
    _In_ WDFFILEOBJECT FileObject
)
{
    UNREFERENCED_PARAMETER(Device);

    NTSTATUS status = STATUS_SUCCESS;
    PFILE_CONTEXT fileContext;
    PUNICODE_STRING fileName;
    WCHAR fullPath[512];
    UNICODE_STRING fullPathStr;
    OBJECT_ATTRIBUTES objAttr;
    IO_STATUS_BLOCK ioStatus;
    HANDLE fileHandle = NULL;

    fileContext = FileGetContext(FileObject);
    fileName = WdfFileObjectGetFileName(FileObject);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: File = %wZ\n", fileName));

    // Build full path: TARGET_DIRECTORY + fileName
    RtlZeroMemory(fullPath, sizeof(fullPath));
    RtlStringCchCopyW(fullPath, sizeof(fullPath) / sizeof(WCHAR), TARGET_DIRECTORY);

    if (fileName && fileName->Length > 0) {
        // Skip leading backslash if present
        PWCHAR nameStart = fileName->Buffer;
        USHORT nameLength = fileName->Length;
        
        if (nameLength >= sizeof(WCHAR) && nameStart[0] == L'\\') {
            nameStart++;
            nameLength -= sizeof(WCHAR);
        }

        RtlStringCchCatNW(fullPath, sizeof(fullPath) / sizeof(WCHAR), nameStart, nameLength / sizeof(WCHAR));
    }

    RtlInitUnicodeString(&fullPathStr, fullPath);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Opening file: %wZ\n", &fullPathStr));

    InitializeObjectAttributes(
        &objAttr,
        &fullPathStr,
        OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE,
        NULL,
        NULL
    );

    // Try to open existing file
    status = ZwCreateFile(
        &fileHandle,
        GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE,
        &objAttr,
        &ioStatus,
        NULL,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        FILE_OPEN_IF, // Open if exists, create if not
        FILE_SYNCHRONOUS_IO_NONALERT,
        NULL,
        0
    );

    if (NT_SUCCESS(status)) {
        fileContext->FileHandle = fileHandle;
        
        // Store file name for later use
        fileContext->FileName.Length = fullPathStr.Length;
        fileContext->FileName.MaximumLength = fullPathStr.Length + sizeof(WCHAR);
        fileContext->FileName.Buffer = (PWCH)ExAllocatePool2(POOL_FLAG_PAGED, fileContext->FileName.MaximumLength, 'eliF');
        
        if (fileContext->FileName.Buffer) {
            RtlCopyUnicodeString(&fileContext->FileName, &fullPathStr);
        }

        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "File opened successfully, handle = 0x%p\n", fileHandle));
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Failed to open file: 0x%x\n", status));
        fileContext->FileHandle = NULL;
    }

    WdfRequestComplete(Request, status);
}

VOID
EvtFileClose(
    _In_ WDFFILEOBJECT FileObject
)
{
    PFILE_CONTEXT fileContext = FileGetContext(FileObject);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtFileClose\n"));

    if (fileContext->FileHandle) {
        ZwClose(fileContext->FileHandle);
        fileContext->FileHandle = NULL;
    }

    if (fileContext->FileName.Buffer) {
        ExFreePoolWithTag(fileContext->FileName.Buffer, 'eliF');
        fileContext->FileName.Buffer = NULL;
    }
}

VOID
EvtIoRead(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t Length
)
{
    UNREFERENCED_PARAMETER(Queue);

    NTSTATUS status;
    WDFFILEOBJECT fileObject;
    PFILE_CONTEXT fileContext;
    PVOID buffer;
    size_t bufferSize;
    IO_STATUS_BLOCK ioStatus;
    LARGE_INTEGER byteOffset;

    fileObject = WdfRequestGetFileObject(Request);
    if (!fileObject) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoRead: No file object\n"));
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }

    fileContext = FileGetContext(fileObject);
    if (!fileContext->FileHandle) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoRead: No file handle\n"));
        WdfRequestComplete(Request, STATUS_INVALID_HANDLE);
        return;
    }

    status = WdfRequestRetrieveOutputBuffer(Request, Length, &buffer, &bufferSize);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfRequestRetrieveOutputBuffer failed: 0x%x\n", status));
        WdfRequestComplete(Request, status);
        return;
    }

    // Get byte offset from request parameters
    WDF_REQUEST_PARAMETERS params;
    WDF_REQUEST_PARAMETERS_INIT(&params);
    WdfRequestGetParameters(Request, &params);
    byteOffset.QuadPart = params.Parameters.Read.DeviceOffset;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoRead: Length = %llu, Offset = %lld\n", (ULONGLONG)Length, byteOffset.QuadPart));

    status = ZwReadFile(
        fileContext->FileHandle,
        NULL,
        NULL,
        NULL,
        &ioStatus,
        buffer,
        (ULONG)bufferSize,
        &byteOffset,
        NULL
    );

    if (NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Read %llu bytes\n", (ULONGLONG)ioStatus.Information));
        WdfRequestCompleteWithInformation(Request, status, ioStatus.Information);
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwReadFile failed: 0x%x\n", status));
        WdfRequestComplete(Request, status);
    }
}

VOID
EvtIoWrite(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t Length
)
{
    UNREFERENCED_PARAMETER(Queue);

    NTSTATUS status;
    WDFFILEOBJECT fileObject;
    PFILE_CONTEXT fileContext;
    PVOID buffer;
    size_t bufferSize;
    IO_STATUS_BLOCK ioStatus;
    LARGE_INTEGER byteOffset;

    fileObject = WdfRequestGetFileObject(Request);
    if (!fileObject) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoWrite: No file object\n"));
        WdfRequestComplete(Request, STATUS_INVALID_DEVICE_REQUEST);
        return;
    }

    fileContext = FileGetContext(fileObject);
    if (!fileContext->FileHandle) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoWrite: No file handle\n"));
        WdfRequestComplete(Request, STATUS_INVALID_HANDLE);
        return;
    }

    status = WdfRequestRetrieveInputBuffer(Request, Length, &buffer, &bufferSize);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfRequestRetrieveInputBuffer failed: 0x%x\n", status));
        WdfRequestComplete(Request, status);
        return;
    }

    // Get byte offset from request parameters
    WDF_REQUEST_PARAMETERS params;
    WDF_REQUEST_PARAMETERS_INIT(&params);
    WdfRequestGetParameters(Request, &params);
    byteOffset.QuadPart = params.Parameters.Write.DeviceOffset;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoWrite: Length = %llu, Offset = %lld\n", (ULONGLONG)Length, byteOffset.QuadPart));

    status = ZwWriteFile(
        fileContext->FileHandle,
        NULL,
        NULL,
        NULL,
        &ioStatus,
        buffer,
        (ULONG)bufferSize,
        &byteOffset,
        NULL
    );

    if (NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Wrote %llu bytes\n", (ULONGLONG)ioStatus.Information));
        WdfRequestCompleteWithInformation(Request, status, ioStatus.Information);
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwWriteFile failed: 0x%x\n", status));
        WdfRequestComplete(Request, status);
    }
}

VOID
EvtIoDeviceControl(
    _In_ WDFQUEUE Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t OutputBufferLength,
    _In_ size_t InputBufferLength,
    _In_ ULONG IoControlCode
)
{
    UNREFERENCED_PARAMETER(Queue);
    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);
    UNREFERENCED_PARAMETER(IoControlCode);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoDeviceControl: IOCTL = 0x%x\n", IoControlCode));

    // Handle device control codes if needed
    WdfRequestComplete(Request, STATUS_NOT_SUPPORTED);
}
