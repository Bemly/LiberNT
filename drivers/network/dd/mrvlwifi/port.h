/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell SDIO multiport read and write bitmaps
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_CTRL_PORT              0
#define MRVL_CTRL_PORT_MASK         0x0001
#define MRVL_MAX_PORTS              16
#define MRVL_MP_REGS_LENGTH         64

#define MRVL_INT_UP_LD              0x01
#define MRVL_INT_DN_LD              0x02

#define MRVL_MP_REG_HOST_INT_STATUS 0x03
#define MRVL_MP_REG_RD_BITMAP_L     0x04
#define MRVL_MP_REG_RD_BITMAP_U     0x05
#define MRVL_MP_REG_WR_BITMAP_L     0x06
#define MRVL_MP_REG_WR_BITMAP_U     0x07
#define MRVL_MP_REG_RD_LEN_P0_L     0x08

typedef struct _MRVL_PORTS
{
    ULONG RdBitmap;
    ULONG WrBitmap;
    ULONG ConfiguredDataMask;
    ULONG DataMask;
    ULONG CurRdPort;
    ULONG CurWrPort;
    ULONG StartRdPort;
    ULONG StartWrPort;
    ULONG EndPort;
} MRVL_PORTS, *PMRVL_PORTS;

VOID
MrvlPortsInit(
    _Out_ PMRVL_PORTS Ports,
    _In_ ULONG StartRdPort,
    _In_ ULONG StartWrPort,
    _In_ ULONG DataMask);

NTSTATUS
MrvlPortsSetEndPort(
    _Inout_ PMRVL_PORTS Ports,
    _In_ ULONG EndPort);

VOID
MrvlPortsLoadRdBitmap(
    _Inout_ PMRVL_PORTS Ports,
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs);

VOID
MrvlPortsLoadWrBitmap(
    _Inout_ PMRVL_PORTS Ports,
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs);

NTSTATUS
MrvlPortsGetRdPort(
    _Inout_ PMRVL_PORTS Ports,
    _Out_ PULONG Port);

NTSTATUS
MrvlPortsGetWrPort(
    _Inout_ PMRVL_PORTS Ports,
    _Out_ PULONG Port);

VOID
MrvlPortsReleaseWrPort(
    _Inout_ PMRVL_PORTS Ports,
    _In_ ULONG Port);

USHORT
MrvlPortsRdLength(
    _In_reads_bytes_(MRVL_MP_REGS_LENGTH) const UCHAR *MpRegs,
    _In_ ULONG Port);
