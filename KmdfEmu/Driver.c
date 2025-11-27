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
EVT_WDFDEVICE_WDM_IRP_PREPROCESS PreprocessIrpFileInfo;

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
    BOOLEAN IsDirectory;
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
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "DriverEntry: DriverObject=0x%p RegistryPath=0x%p\n", DriverObject, RegistryPath));

    WDF_DRIVER_CONFIG_INIT(&config, KmdfHelloWorldEvtDeviceAdd);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "DriverEntry: WDF_DRIVER_CONFIG initialized\n"));

    status = WdfDriverCreate(DriverObject,
        RegistryPath,
        WDF_NO_OBJECT_ATTRIBUTES,
        &config,
        WDF_NO_HANDLE
    );

    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "DriverEntry: WdfDriverCreate failed: 0x%x\n", status));
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "DriverEntry: WdfDriverCreate succeeded\n"));
    }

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
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceAdd: DeviceInit=0x%p\n", DeviceInit));

    // Set device name
    RtlInitUnicodeString(&deviceName, L"\\Device\\KmdfEmu");
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceAdd: DeviceName=%wZ\n", &deviceName));
    status = WdfDeviceInitAssignName(DeviceInit, &deviceName);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceInitAssignName failed: 0x%x\n", status));
        return status;
    }

    // Prefer buffered I/O for typical user-mode clients
    WdfDeviceInitSetIoType(DeviceInit, WdfDeviceIoBuffered);

    // Preprocess file information IRPs so we can query/set attributes and sizes
    status = WdfDeviceInitAssignWdmIrpPreprocessCallback(
        DeviceInit,
        PreprocessIrpFileInfo,
        IRP_MJ_QUERY_INFORMATION,
        NULL,
        0);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Assign preprocess for QUERY_INFORMATION failed: 0x%x\n", status));
        return status;
    }
    status = WdfDeviceInitAssignWdmIrpPreprocessCallback(
        DeviceInit,
        PreprocessIrpFileInfo,
        IRP_MJ_SET_INFORMATION,
        NULL,
        0);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Assign preprocess for SET_INFORMATION failed: 0x%x\n", status));
        return status;
    }

    // Configure file object handling
    WDF_FILEOBJECT_CONFIG_INIT(
        &fileConfig,
        EvtDeviceFileCreate,
        EvtFileClose,
        WDF_NO_EVENT_CALLBACK // Cleanup
    );

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceAdd: File object config initialized\n"));

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&fileAttributes, FILE_CONTEXT);
    fileAttributes.SynchronizationScope = WdfSynchronizationScopeNone;

    WdfDeviceInitSetFileObjectConfig(
        DeviceInit,
        &fileConfig,
        &fileAttributes
    );

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceAdd: File object config set on DeviceInit\n"));

    // Initialize device attributes with context
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&deviceAttributes, DEVICE_CONTEXT);

    // Create the device object
    status = WdfDeviceCreate(&DeviceInit, &deviceAttributes, &hDevice);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceCreate failed: 0x%x\n", status));
        return status;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceCreate succeeded: hDevice=0x%p\n", hDevice));

    deviceContext = DeviceGetContext(hDevice);
    deviceContext->Device = hDevice;

    // Create symbolic link in the global DOS devices namespace
    RtlInitUnicodeString(&symbolicLink, L"\\??\\Driver");
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceAdd: SymbolicLink=%wZ\n", &symbolicLink));
    status = WdfDeviceCreateSymbolicLink(hDevice, &symbolicLink);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfDeviceCreateSymbolicLink failed: 0x%x\n", status));
        return status;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Symbolic link created: \\??\\Driver\n"));

    // Configure I/O queue
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchSequential);

    queueConfig.EvtIoRead = EvtIoRead;
    queueConfig.EvtIoWrite = EvtIoWrite;
    queueConfig.EvtIoDeviceControl = EvtIoDeviceControl;

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceAdd: Queue config set (Read=%p Write=%p Ioctl=%p)\n", EvtIoRead, EvtIoWrite, EvtIoDeviceControl));

    status = WdfIoQueueCreate(hDevice, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, &queue);
    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfIoQueueCreate failed: 0x%x\n", status));
        return status;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "WdfIoQueueCreate succeeded: queue=0x%p\n", queue));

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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Enter\n"));
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: FileObject=0x%p FileContext=0x%p\n", FileObject, fileContext));
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: File = %wZ\n", fileName));

    // Build full path: TARGET_DIRECTORY + fileName
    RtlZeroMemory(fullPath, sizeof(fullPath));
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Cleared fullPath buffer\n"));
    RtlStringCchCopyW(fullPath, sizeof(fullPath) / sizeof(WCHAR), TARGET_DIRECTORY);
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Copied TARGET_DIRECTORY=%ws\n", TARGET_DIRECTORY));

    if (fileName && fileName->Length > 0) {
        // Skip leading backslash if present
        PWCHAR nameStart = fileName->Buffer;
        USHORT nameLength = fileName->Length;
        
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Original fileName Buffer=0x%p Length=%u\n", fileName->Buffer, fileName->Length));
        
        if (nameLength >= sizeof(WCHAR) && nameStart[0] == L'\\') {
            nameStart++;
            nameLength -= sizeof(WCHAR);
            KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Stripped leading backslash\n"));
        }

        RtlStringCchCatNW(fullPath, sizeof(fullPath) / sizeof(WCHAR), nameStart, nameLength / sizeof(WCHAR));
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Appended name to fullPath\n"));
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: No fileName provided\n"));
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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwCreateFile returned status=0x%x fileHandle=0x%p ioStatus.Information=%llu\n", status, fileHandle, (ULONGLONG)ioStatus.Information));

    if (!NT_SUCCESS(status)) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwCreateFile failed: 0x%x\n", status));
    }

    // If open succeeded, query whether the target is a directory
    if (NT_SUCCESS(status)) {
        IO_STATUS_BLOCK queryStatus = {0};
        FILE_BASIC_INFORMATION basicInfo = {0};
        NTSTATUS qstatus = ZwQueryInformationFile(fileHandle, &queryStatus, &basicInfo, sizeof(basicInfo), FileBasicInformation);
        if (NT_SUCCESS(qstatus)) {
            if (basicInfo.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwQueryInformationFile: opened path is a directory\n"));
                fileContext->IsDirectory = TRUE;
            } else {
                fileContext->IsDirectory = FALSE;
            }
        } else {
            KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwQueryInformationFile failed: 0x%x\n", qstatus));
            fileContext->IsDirectory = FALSE;
        }
    }

    if (NT_SUCCESS(status)) {
        fileContext->FileHandle = fileHandle;
        
        // Store file name for later use
        fileContext->FileName.Length = fullPathStr.Length;
        fileContext->FileName.MaximumLength = fullPathStr.Length + sizeof(WCHAR);
        fileContext->FileName.Buffer = (PWCH)ExAllocatePool2(POOL_FLAG_PAGED, fileContext->FileName.MaximumLength, 'eliF');
        
        if (fileContext->FileName.Buffer) {
            RtlCopyUnicodeString(&fileContext->FileName, &fullPathStr);
            KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Stored FileName Buffer=0x%p Length=%u\n", fileContext->FileName.Buffer, fileContext->FileName.Length));
        } else {
            KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Failed to allocate memory for FileName\n"));
        }

        // Attach our FILE_CONTEXT to the WDM FILE_OBJECT for preprocess IRPs
        {
            PFILE_OBJECT wdmFileObject = WdfFileObjectWdmGetFileObject(FileObject);
            KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: WDM FILE_OBJECT=0x%p\n", wdmFileObject));
            if (wdmFileObject) {
                wdmFileObject->FsContext = fileContext;
                KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Set FsContext to FILE_CONTEXT=0x%p\n", fileContext));
            }
        }

        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "File opened successfully, handle = 0x%p\n", fileHandle));
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "Failed to open file: 0x%x\n", status));
        fileContext->FileHandle = NULL;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtDeviceFileCreate: Completing request with status=0x%x\n", status));
    WdfRequestComplete(Request, status);
}

VOID
EvtFileClose(
    _In_ WDFFILEOBJECT FileObject
)
{
    PFILE_CONTEXT fileContext = FileGetContext(FileObject);

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtFileClose: Enter FileObject=0x%p FileContext=0x%p\n", FileObject, fileContext));

    if (fileContext->FileHandle) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtFileClose: Closing handle 0x%p\n", fileContext->FileHandle));
        ZwClose(fileContext->FileHandle);
        fileContext->FileHandle = NULL;
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtFileClose: No handle to close\n"));
    }

    if (fileContext->FileName.Buffer) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtFileClose: Freeing FileName Buffer=0x%p Length=%u\n", fileContext->FileName.Buffer, fileContext->FileName.Length));
        ExFreePoolWithTag(fileContext->FileName.Buffer, 'eliF');
        fileContext->FileName.Buffer = NULL;
        fileContext->FileName.Length = 0;
        fileContext->FileName.MaximumLength = 0;
    } else {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtFileClose: No FileName buffer to free\n"));
    }
}

// Preprocess handler for file information IRPs
NTSTATUS
PreprocessIrpFileInfo(
    _In_ WDFDEVICE Device,
    _Inout_ PIRP Irp
)
{
    UNREFERENCED_PARAMETER(Device);

    PIO_STACK_LOCATION stack = IoGetCurrentIrpStackLocation(Irp);
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    IO_STATUS_BLOCK ioStatus = {0};

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: Enter Irp=0x%p\n", Irp));

    if (!stack || !stack->FileObject) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: Missing stack or FileObject\n"));
        Irp->IoStatus.Status = STATUS_INVALID_PARAMETER;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_PARAMETER;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: MajorFunction=0x%x\n", stack->MajorFunction));

    PFILE_CONTEXT fileContext = (PFILE_CONTEXT)stack->FileObject->FsContext;
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: FileObject=0x%p FsContext=0x%p\n", stack->FileObject, fileContext));

    if (!fileContext || !fileContext->FileHandle) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: Invalid FILE_CONTEXT or handle\n"));
        Irp->IoStatus.Status = STATUS_INVALID_HANDLE;
        Irp->IoStatus.Information = 0;
        IoCompleteRequest(Irp, IO_NO_INCREMENT);
        return STATUS_INVALID_HANDLE;
    }

    switch (stack->MajorFunction) {
    case IRP_MJ_QUERY_INFORMATION:
    {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: QUERY_INFORMATION Length=%lu Class=%u\n", stack->Parameters.QueryFile.Length, stack->Parameters.QueryFile.FileInformationClass));
        if (!Irp->AssociatedIrp.SystemBuffer) {
            status = STATUS_INVALID_PARAMETER;
            break;
        }
        status = ZwQueryInformationFile(
            fileContext->FileHandle,
            &ioStatus,
            Irp->AssociatedIrp.SystemBuffer,
            stack->Parameters.QueryFile.Length,
            stack->Parameters.QueryFile.FileInformationClass);
        break;
    }
    case IRP_MJ_SET_INFORMATION:
    {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: SET_INFORMATION Length=%lu Class=%u\n", stack->Parameters.SetFile.Length, stack->Parameters.SetFile.FileInformationClass));
        if (!Irp->AssociatedIrp.SystemBuffer) {
            status = STATUS_INVALID_PARAMETER;
            break;
        }
        status = ZwSetInformationFile(
            fileContext->FileHandle,
            &ioStatus,
            Irp->AssociatedIrp.SystemBuffer,
            stack->Parameters.SetFile.Length,
            stack->Parameters.SetFile.FileInformationClass);
        break;
    }
    default:
        status = STATUS_INVALID_DEVICE_REQUEST;
        break;
    }

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "PreprocessIrpFileInfo: Completing Irp status=0x%x info=%llu\n", status, (ULONGLONG)ioStatus.Information));

    Irp->IoStatus.Status = status;
    Irp->IoStatus.Information = NT_SUCCESS(status) ? ioStatus.Information : 0;
    IoCompleteRequest(Irp, IO_NO_INCREMENT);
    return status;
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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoRead: Enter Request=0x%p Length=%llu\n", Request, (ULONGLONG)Length));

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

    if (fileContext->IsDirectory) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoRead: Attempt to read from a directory handle denied\n"));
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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoRead: Length = %llu, Offset = %lld, bufferSize=%llu\n", (ULONGLONG)Length, byteOffset.QuadPart, (ULONGLONG)bufferSize));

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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwReadFile returned status=0x%x ioStatus.Information=%llu\n", status, (ULONGLONG)ioStatus.Information));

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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoWrite: Enter Request=0x%p Length=%llu\n", Request, (ULONGLONG)Length));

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

    if (fileContext->IsDirectory) {
        KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoWrite: Attempt to write to a directory handle denied\n"));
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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoWrite: Length = %llu, Offset = %lld, bufferSize=%llu\n", (ULONGLONG)Length, byteOffset.QuadPart, (ULONGLONG)bufferSize));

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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "ZwWriteFile returned status=0x%x ioStatus.Information=%llu\n", status, (ULONGLONG)ioStatus.Information));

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

    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoDeviceControl: Enter Request=0x%p IoControlCode=0x%x OutputLen=%llu InputLen=%llu\n", Request, IoControlCode, (ULONGLONG)OutputBufferLength, (ULONGLONG)InputBufferLength));

    // Handle device control codes if needed
    KdPrintEx((DPFLTR_IHVDRIVER_ID, DPFLTR_ERROR_LEVEL, "EvtIoDeviceControl: IOCTL = 0x%x not supported\n", IoControlCode));
    WdfRequestComplete(Request, STATUS_NOT_SUPPORTED);
}
