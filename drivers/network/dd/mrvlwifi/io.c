/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     SDIO packet service: command responses, events, receive and transmit
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

#define NDEBUG
#include <debug.h>

#define MRVL_NBL_LINK(_Nbl) ((PLIST_ENTRY)&(_Nbl)->MiniportReserved[0])

C_ASSERT(sizeof(LIST_ENTRY) <= sizeof(((PNET_BUFFER_LIST)0)->MiniportReserved));

BOOLEAN
MrvlIsAssociated(
    _In_ PMRVL_ADAPTER Adapter)
{
    BOOLEAN Associated;

    NdisAcquireSpinLock(&Adapter->Lock);
    Associated = Adapter->Associated;
    NdisReleaseSpinLock(&Adapter->Lock);
    return Associated;
}

VOID
MrvlIoWake(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    KeSetEvent(&Adapter->ServiceWake, IO_NO_INCREMENT, FALSE);
}

VOID
NTAPI
MrvlIoCardInterrupt(
    _In_ PVOID Context,
    _In_ ULONG InterruptType)
{
    PMRVL_ADAPTER Adapter = Context;

    ASSERT(Adapter != NULL);
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    UNREFERENCED_PARAMETER(InterruptType);

    InterlockedExchange(&Adapter->CardInterruptPending, 1);
    MrvlIoWake(Adapter);
}

static
VOID
MrvlIoHandleEvent(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    ULONG EventId;

    if (!NT_SUCCESS(MrvlEventParse(Packet, Length, &EventId)))
    {
        DPRINT1("MRVL: malformed event packet\n");
        return;
    }

    switch (EventId)
    {
        case MRVL_EVENT_LINK_LOST:
        case MRVL_EVENT_DEAUTHENTICATED:
        case MRVL_EVENT_DISASSOCIATED:
            DPRINT("MRVL: event %lu, connection lost\n", EventId);
            NdisAcquireSpinLock(&Adapter->Lock);
            if (Adapter->Associated)
            {
                Adapter->Associated = FALSE;
                Adapter->DisconnectEvent = EventId;
                Adapter->DisconnectReason = MrvlEventReason(Packet, Length);
                InterlockedOr(&Adapter->EventFlags, MRVL_EVT_DISCONNECT);
            }
            NdisReleaseSpinLock(&Adapter->Lock);
            MrvlIoWake(Adapter);
            break;
        default:
            DPRINT("MRVL: event 0x%lx ignored\n", EventId);
            break;
    }
}

static
VOID
MrvlIoHandleData(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_reads_bytes_(Length) const UCHAR *Packet,
    _In_ ULONG Length)
{
    PMRVL_RX_BUF Rb;
    PNET_BUFFER_LIST Nbl;
    MRVL_RX_INFO Info;
    UCHAR Bssid[MRVL_ADDRESS_LENGTH];
    ULONG FrameLength;
    LONG Rssi;
    NTSTATUS Status;

    NdisAcquireSpinLock(&Adapter->Lock);
    RtlCopyMemory(Bssid, Adapter->ConnectedBssid, sizeof(Bssid));
    Rssi = Adapter->ConnectedRssi;
    if (!Adapter->Associated || Adapter->Paused != 0 || Adapter->Halting != 0)
    {
        NdisReleaseSpinLock(&Adapter->Lock);
        return;
    }
    NdisReleaseSpinLock(&Adapter->Lock);

    Rb = MrvlAllocate(sizeof(*Rb));
    if (Rb == NULL)
    {
        return;
    }
    Status = MrvlFrameParseRx(Packet, Length, Bssid, Rb->Frame, sizeof(Rb->Frame), &FrameLength, &Info);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: bad data packet (0x%08lx)\n", Status);
        MrvlFree(Rb);
        return;
    }

    Rb->Mdl = IoAllocateMdl(Rb->Frame, FrameLength, FALSE, FALSE, NULL);
    if (Rb->Mdl == NULL)
    {
        MrvlFree(Rb);
        return;
    }
    MmBuildMdlForNonPagedPool(Rb->Mdl);
    Nbl = NdisAllocateNetBufferAndNetBufferList(Adapter->RxNblPool, 0, 0, Rb->Mdl, 0, FrameLength);
    if (Nbl == NULL)
    {
        IoFreeMdl(Rb->Mdl);
        MrvlFree(Rb);
        return;
    }

    Rb->Context.Header.Type = NDIS_OBJECT_TYPE_DEFAULT;
    Rb->Context.Header.Revision = DOT11_EXTSTA_RECV_CONTEXT_REVISION_1;
    Rb->Context.Header.Size = sizeof(Rb->Context);
    Rb->Context.uChCenterFrequency = 0;
    Rb->Context.usNumberOfMPDUsReceived = 1;
    Rb->Context.lRSSI = Rssi;
    Nbl->MiniportReserved[0] = Rb;
    Nbl->SourceHandle = Adapter->MiniportAdapterHandle;
    NET_BUFFER_LIST_STATUS(Nbl) = NDIS_STATUS_SUCCESS;
    NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
    NET_BUFFER_LIST_INFO(Nbl, MediaSpecificInformation) = &Rb->Context;

    NdisAcquireSpinLock(&Adapter->Lock);
    if (Adapter->OutstandingRx++ == 0)
    {
        KeResetEvent(&Adapter->RxDrained);
    }
    if (Adapter->RxTail != NULL)
    {
        NET_BUFFER_LIST_NEXT_NBL(Adapter->RxTail) = Nbl;
    }
    else
    {
        Adapter->RxHead = Nbl;
    }
    Adapter->RxTail = Nbl;
    Adapter->RxCount++;
    NdisReleaseSpinLock(&Adapter->Lock);
    InterlockedIncrement64(&Adapter->RxOkCount);
}

static
NTSTATUS
MrvlIoReadPacket(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ ULONG Port,
    _Out_writes_bytes_(MRVL_FW_SCRATCH_SIZE) PUCHAR Buffer,
    _Out_ PULONG Length)
{
    ULONG ReadLength = MrvlPortsRdLength(Adapter->MpRegs, Port);

    if (ReadLength <= MRVL_SDIO_HDR_LEN || ReadLength > MRVL_FW_UPLD_SIZE)
    {
        DPRINT1("MRVL: port %lu length %lu out of range\n", Port, ReadLength);
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    ReadLength = ((ReadLength + MRVL_SDIO_BLOCK_SIZE - 1) / MRVL_SDIO_BLOCK_SIZE) * MRVL_SDIO_BLOCK_SIZE;
    *Length = ReadLength;
    return MrvlSdioReadPort(&Adapter->Sdio, Adapter->IoPort + Port, Buffer, ReadLength);
}

NTSTATUS
MrvlIoDrain(
    _Inout_ PMRVL_ADAPTER Adapter,
    _Out_ PBOOLEAN GotResponse)
{
    NTSTATUS Status;
    ULONG Port;
    ULONG Length;

    ASSERT(Adapter != NULL);
    ASSERT(GotResponse != NULL);
    ASSERT(KeGetCurrentIrql() <= APC_LEVEL);

    *GotResponse = FALSE;

    Status = MrvlSdioReadRegs(&Adapter->Sdio, Adapter->MpRegs);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    MrvlPortsLoadRdBitmap(&Adapter->Ports, Adapter->MpRegs);

    for (;;)
    {
        Status = MrvlPortsGetRdPort(&Adapter->Ports, &Port);
        if (Status == STATUS_NO_MORE_ENTRIES)
        {
            return STATUS_SUCCESS;
        }
        ASSERT(NT_SUCCESS(Status));

        if (Port == MRVL_CTRL_PORT)
        {
            Status = MrvlIoReadPacket(Adapter, Port, Adapter->RespBuffer, &Length);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            switch (Adapter->RespBuffer[2])
            {
                case MRVL_SDIO_TYPE_CMD:
                    *GotResponse = TRUE;
                    break;
                case MRVL_SDIO_TYPE_EVENT:
                    MrvlIoHandleEvent(Adapter, Adapter->RespBuffer, Length);
                    break;
                default:
                    DPRINT1("MRVL: control port packet of type %u dropped\n", Adapter->RespBuffer[2]);
                    break;
            }
        }
        else
        {
            Status = MrvlIoReadPacket(Adapter, Port, Adapter->RxBuffer, &Length);
            if (!NT_SUCCESS(Status))
            {
                return Status;
            }
            if (Adapter->RxBuffer[2] == MRVL_SDIO_TYPE_DATA)
            {
                MrvlIoHandleData(Adapter, Adapter->RxBuffer, Length);
            }
            else
            {
                DPRINT1("MRVL: data port %lu packet of type %u dropped\n", Port, Adapter->RxBuffer[2]);
            }
        }
    }
}

VOID
MrvlIoIndicateRx(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Head;
    ULONG Count;

    NdisAcquireSpinLock(&Adapter->Lock);
    Head = Adapter->RxHead;
    Count = Adapter->RxCount;
    Adapter->RxHead = NULL;
    Adapter->RxTail = NULL;
    Adapter->RxCount = 0;
    NdisReleaseSpinLock(&Adapter->Lock);

    if (Head == NULL)
    {
        return;
    }
    if (Adapter->Paused != 0 || Adapter->Halting != 0)
    {
        MrvlIoReturnNbls(Adapter, Head);
        return;
    }
    NdisMIndicateReceiveNetBufferLists(Adapter->MiniportAdapterHandle, Head, NDIS_DEFAULT_PORT_NUMBER, Count, 0);
}

VOID
MrvlIoReturnNbls(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists)
{
    PNET_BUFFER_LIST Nbl = NetBufferLists;

    while (Nbl != NULL)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        PMRVL_RX_BUF Rb = Nbl->MiniportReserved[0];

        ASSERT(Rb != NULL);
        NdisFreeNetBufferList(Nbl);
        IoFreeMdl(Rb->Mdl);
        MrvlFree(Rb);

        NdisAcquireSpinLock(&Adapter->Lock);
        ASSERT(Adapter->OutstandingRx > 0);
        if (--Adapter->OutstandingRx == 0)
        {
            KeSetEvent(&Adapter->RxDrained, IO_NO_INCREMENT, FALSE);
        }
        NdisReleaseSpinLock(&Adapter->Lock);
        Nbl = Next;
    }
}

VOID
MrvlIoProcessEvents(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    KeWaitForSingleObject(&Adapter->EventLock, Executive, KernelMode, FALSE, NULL);
    if ((InterlockedAnd(&Adapter->EventFlags, ~MRVL_EVT_DISCONNECT) & MRVL_EVT_DISCONNECT) != 0)
    {
        MrvlConnectionLost(Adapter);
    }
    KeReleaseMutex(&Adapter->EventLock, FALSE);
}

static
NDIS_STATUS
MrvlIoSendOne(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER Nb)
{
    ULONG FrameLength = NET_BUFFER_DATA_LENGTH(Nb);
    PUCHAR Frame;
    ULONG WireLength;
    ULONG Port = 0;
    ULONG Tries;
    USHORT EtherType;
    BOOLEAN Got;
    NTSTATUS Status;

    if (FrameLength > MRVL_RX_FRAME_MAX)
    {
        return NDIS_STATUS_INVALID_LENGTH;
    }
    if (!MrvlIsAssociated(Adapter))
    {
        return NDIS_STATUS_MEDIA_DISCONNECTED;
    }
    Frame = NdisGetDataBuffer(Nb, FrameLength, Adapter->TxFrame, 1, 0);
    if (Frame == NULL)
    {
        return NDIS_STATUS_RESOURCES;
    }
    Status = MrvlFrameBuildTx(Adapter->TxWire, MRVL_CMD_WIRE_MAX, Frame, FrameLength, &WireLength, &EtherType);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: unsupported transmit frame of %lu bytes (0x%08lx)\n", FrameLength, Status);
        return NDIS_STATUS_INVALID_DATA;
    }

    for (Tries = 0; Tries < MRVL_TX_PORT_TRIES; Tries++)
    {
        Status = MrvlIoDrain(Adapter, &Got);
        if (!NT_SUCCESS(Status))
        {
            return NDIS_STATUS_FAILURE;
        }
        MrvlPortsLoadWrBitmap(&Adapter->Ports, Adapter->MpRegs);
        if (NT_SUCCESS(MrvlPortsGetWrPort(&Adapter->Ports, &Port)))
        {
            break;
        }
        MrvlSdioOps.Delay(&Adapter->Sdio, 500);
    }
    if (Tries == MRVL_TX_PORT_TRIES)
    {
        DPRINT1("MRVL: no transmit port\n");
        return NDIS_STATUS_RESOURCES;
    }

    Status = MrvlSdioOps.WritePort(&Adapter->Sdio, Adapter->IoPort + Port, Adapter->TxWire, WireLength);
    if (!NT_SUCCESS(Status))
    {
        DPRINT1("MRVL: transmit write failed (0x%08lx)\n", Status);
        MrvlPortsReleaseWrPort(&Adapter->Ports, Port);
        return NDIS_STATUS_FAILURE;
    }
    return NDIS_STATUS_SUCCESS;
}

static
VOID
MrvlIoCompleteSend(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST Nbl,
    _In_ NDIS_STATUS Status)
{
    NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
    NET_BUFFER_LIST_STATUS(Nbl) = Status;
    if (Status == NDIS_STATUS_SUCCESS)
    {
        InterlockedIncrement64(&Adapter->TxOkCount);
    }
    else
    {
        InterlockedIncrement64(&Adapter->TxErrCount);
    }
    NdisMSendNetBufferListsComplete(Adapter->MiniportAdapterHandle, Nbl,
                                    KeGetCurrentIrql() == DISPATCH_LEVEL ? NDIS_SEND_COMPLETE_FLAGS_DISPATCH_LEVEL : 0);
}

static
PNET_BUFFER_LIST
MrvlIoDequeueSend(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Nbl = NULL;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
    if (!IsListEmpty(&Adapter->TxQueue))
    {
        PLIST_ENTRY Entry = RemoveHeadList(&Adapter->TxQueue);

        Nbl = CONTAINING_RECORD(Entry, NET_BUFFER_LIST, MiniportReserved);
    }
    KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
    return Nbl;
}

VOID
MrvlIoQueueSend(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ PNET_BUFFER_LIST NetBufferLists,
    _In_ ULONG SendFlags)
{
    PNET_BUFFER_LIST Nbl = NetBufferLists;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(SendFlags);

    while (Nbl != NULL)
    {
        PNET_BUFFER_LIST Next = NET_BUFFER_LIST_NEXT_NBL(Nbl);
        NDIS_STATUS Rejected = NDIS_STATUS_SUCCESS;

        NET_BUFFER_LIST_NEXT_NBL(Nbl) = NULL;
        KeAcquireSpinLock(&Adapter->TxLock, &OldIrql);
        if (Adapter->Halting != 0)
        {
            Rejected = NDIS_STATUS_FAILURE;
        }
        else if (Adapter->Paused != 0)
        {
            Rejected = NDIS_STATUS_PAUSED;
        }
        else
        {
            InsertTailList(&Adapter->TxQueue, MRVL_NBL_LINK(Nbl));
        }
        KeReleaseSpinLock(&Adapter->TxLock, OldIrql);
        if (Rejected != NDIS_STATUS_SUCCESS)
        {
            MrvlIoCompleteSend(Adapter, Nbl, Rejected);
        }
        Nbl = Next;
    }
    MrvlIoWake(Adapter);
}

VOID
MrvlIoFailQueuedSends(
    _Inout_ PMRVL_ADAPTER Adapter,
    _In_ NDIS_STATUS Status)
{
    PNET_BUFFER_LIST Nbl;

    while ((Nbl = MrvlIoDequeueSend(Adapter)) != NULL)
    {
        MrvlIoCompleteSend(Adapter, Nbl, Status);
    }
}

static
VOID
MrvlIoServiceOnce(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    PNET_BUFFER_LIST Nbl;
    BOOLEAN Got;
    BOOLEAN Interrupted;
    NTSTATUS Status;

    Interrupted = InterlockedExchange(&Adapter->CardInterruptPending, 0) != 0;
    KeWaitForSingleObject(&Adapter->CmdLock, Executive, KernelMode, FALSE, NULL);
    Status = MrvlIoDrain(Adapter, &Got);
    if (Interrupted)
    {
        MrvlSdioAcknowledgeInterrupt(&Adapter->Sdio);
    }
    if (!NT_SUCCESS(Status) && Status != Adapter->LastIoStatus)
    {
        DPRINT1("MRVL: service poll failed (0x%08lx)\n", Status);
    }
    Adapter->LastIoStatus = Status;
    if (Got)
    {
        DPRINT1("MRVL: unexpected command response dropped\n");
    }

    while (NT_SUCCESS(Status) && (Nbl = MrvlIoDequeueSend(Adapter)) != NULL)
    {
        PNET_BUFFER Nb;
        NDIS_STATUS SendStatus = NDIS_STATUS_SUCCESS;

        for (Nb = NET_BUFFER_LIST_FIRST_NB(Nbl); Nb != NULL && SendStatus == NDIS_STATUS_SUCCESS; Nb = NET_BUFFER_NEXT_NB(Nb))
        {
            SendStatus = MrvlIoSendOne(Adapter, Nb);
        }
        MrvlIoCompleteSend(Adapter, Nbl, SendStatus);
    }
    if (!NT_SUCCESS(Status))
    {
        MrvlIoFailQueuedSends(Adapter, NDIS_STATUS_FAILURE);
    }
    KeReleaseMutex(&Adapter->CmdLock, FALSE);

    MrvlIoIndicateRx(Adapter);
    MrvlIoProcessEvents(Adapter);
}

static
VOID
NTAPI
MrvlIoServiceThread(
    _In_ PVOID Context)
{
    PMRVL_ADAPTER Adapter = Context;
    PVOID Events[2];
    NTSTATUS Status;

    Events[0] = &Adapter->ServiceStop;
    Events[1] = &Adapter->ServiceWake;

    for (;;)
    {
        Status = KeWaitForMultipleObjects(2, Events, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);
        ASSERT(Status == STATUS_WAIT_0 || Status == STATUS_WAIT_1);
        if (Status == STATUS_WAIT_0)
        {
            break;
        }
        MrvlIoServiceOnce(Adapter);
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
MrvlIoStart(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    HANDLE Thread;
    NTSTATUS Status;

    ASSERT(Adapter->ServiceThread == NULL);

    Status = PsCreateSystemThread(&Thread, THREAD_ALL_ACCESS, NULL, NULL, NULL, MrvlIoServiceThread, Adapter);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }
    Status = ObReferenceObjectByHandle(Thread, THREAD_ALL_ACCESS, NULL, KernelMode, (PVOID *)&Adapter->ServiceThread, NULL);
    ZwClose(Thread);
    if (!NT_SUCCESS(Status))
    {
        KeSetEvent(&Adapter->ServiceStop, IO_NO_INCREMENT, FALSE);
        Adapter->ServiceThread = NULL;
    }
    return Status;
}

VOID
MrvlIoStop(
    _Inout_ PMRVL_ADAPTER Adapter)
{
    if (Adapter->ServiceThread == NULL)
    {
        return;
    }
    KeSetEvent(&Adapter->ServiceStop, IO_NO_INCREMENT, FALSE);
    KeWaitForSingleObject(Adapter->ServiceThread, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(Adapter->ServiceThread);
    Adapter->ServiceThread = NULL;
}
