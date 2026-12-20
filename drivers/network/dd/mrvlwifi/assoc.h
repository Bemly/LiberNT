/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_ASSOCIATE command construction and response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define MRVL_TLV_PHY_DS                 3
#define MRVL_TLV_CF                     4
#define MRVL_TLV_SUPPORTED_RATES        1
#define MRVL_TLV_AUTH_TYPE              0x011F

#define MRVL_IE_SUPPORTED_RATES         1
#define MRVL_IE_EXTENDED_RATES          50
#define MRVL_IE_RSN                     48

#define MRVL_ASSOC_FIXED_LEN            13
#define MRVL_ASSOC_LISTEN_INTERVAL      10
#define MRVL_ASSOC_RSP_FIXED_LEN        6
#define MRVL_ASSOC_CAP_MASK             0x25FF
#define MRVL_ASSOC_MAX_RATES            12
#define MRVL_ASSOC_AUTH_OPEN            0
#define MRVL_ASSOC_AID_MASK             0x3FFF
#define MRVL_ASSOC_BAND_2GHZ_LAST_CH    14

#define MRVL_RSN_IE_LENGTH              22
#define MRVL_RSN_SUITE_TKIP             2
#define MRVL_RSN_SUITE_CCMP             4
#define MRVL_RSN_AKM_PSK                2

NTSTATUS
MrvlAssocBuildRsnIe(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ UCHAR GroupSuite,
    _In_ UCHAR PairwiseSuite,
    _In_ UCHAR AkmSuite,
    _Out_ PULONG Length);

NTSTATUS
MrvlAssocBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _Out_ PULONG Length);

NTSTATUS
MrvlAssocParse(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PUSHORT Capability,
    _Out_ PUSHORT StatusCode,
    _Out_ PUSHORT Aid,
    _Outptr_result_bytebuffer_(*IeLength) const UCHAR **Ie,
    _Out_ PULONG IeLength);
