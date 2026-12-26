#include <ntddk.h>

NTKERNELAPI NTSTATUS PsLookupProcessByProcessId(HANDLE ProcessId, PEPROCESS* Process);
NTKERNELAPI NTSTATUS MmCopyVirtualMemory(PEPROCESS SourceProcess, PVOID SourceAddress,
                                         PEPROCESS TargetProcess, PVOID TargetAddress,
                                         SIZE_T BufferSize, KPROCESSOR_MODE PreviousMode,
                                         PSIZE_T ReturnSize);

#define RRKM_DEVICE L"\\Device\\rrkm"
#define RRKM_IOCTL_READ CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)

typedef struct _RRKM_READ {
    ULONG   pid;
    ULONG   size;
    ULONG64 address;
} RRKM_READ;

static NTSTATUS DoRead(PVOID buf, ULONG inLen, ULONG outLen, PULONG info) {
    if (inLen < sizeof(RRKM_READ)) return STATUS_BUFFER_TOO_SMALL;
    RRKM_READ* r = (RRKM_READ*)buf;

    __try {
        ProbeForWrite(buf, sizeof(RRKM_READ), 1);
        if (r->size == 0 || r->size > 0x1000) return STATUS_INVALID_PARAMETER;
        if (outLen < sizeof(RRKM_READ) + r->size) return STATUS_BUFFER_TOO_SMALL;

        PEPROCESS proc = NULL;
        if (!NT_SUCCESS(PsLookupProcessByProcessId((HANDLE)(ULONG_PTR)r->pid, &proc)))
            return STATUS_NOT_FOUND;

        SIZE_T copied = 0;
        NTSTATUS st = MmCopyVirtualMemory(proc, (PVOID)(ULONG_PTR)r->address,
                                          PsGetCurrentProcess(),
                                          (PVOID)((PUCHAR)buf + sizeof(RRKM_READ)),
                                          r->size, KernelMode, &copied);
        ObDereferenceObject(proc);
        if (!NT_SUCCESS(st)) return st;

        *info = sizeof(RRKM_READ) + (ULONG)copied;
        return STATUS_SUCCESS;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

static NTSTATUS DispatchCreateClose(PDEVICE_OBJECT dev, PIRP irp) {
    UNREFERENCED_PARAMETER(dev);
    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS DispatchIoctl(PDEVICE_OBJECT dev, PIRP irp) {
    UNREFERENCED_PARAMETER(dev);
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    ULONG info = 0;

    if (s->Parameters.DeviceIoControl.IoControlCode == RRKM_IOCTL_READ)
        st = DoRead(irp->AssociatedIrp.SystemBuffer,
                    s->Parameters.DeviceIoControl.InputBufferLength,
                    s->Parameters.DeviceIoControl.OutputBufferLength, &info);

    irp->IoStatus.Status = st;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING reg) {
    UNREFERENCED_PARAMETER(reg);
    UNICODE_STRING name;
    RtlInitUnicodeString(&name, RRKM_DEVICE);

    PDEVICE_OBJECT dev = NULL;
    NTSTATUS st = IoCreateDevice(drv, 0, &name, FILE_DEVICE_UNKNOWN, 0, FALSE, &dev);
    if (!NT_SUCCESS(st)) return st;

    drv->MajorFunction[IRP_MJ_CREATE] = DispatchCreateClose;
    drv->MajorFunction[IRP_MJ_CLOSE] = DispatchCreateClose;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = DispatchIoctl;
    return STATUS_SUCCESS;
}
