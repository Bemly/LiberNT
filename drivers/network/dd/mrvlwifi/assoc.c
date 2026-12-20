/*
 * PROJECT:     LiberNT Marvell Native 802.11 Miniport
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell 802_11_ASSOCIATE command construction and response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "mrvlwifi.h"

static const UCHAR MrvlAssocCardRates[] = MRVL_SCAN_RATES_INIT;

static
VOID
MrvlAssocPutLe16(
    _Out_ PUCHAR Destination,
    _In_ USHORT Value)
{
    Destination[0] = (UCHAR)Value;
    Destination[1] = (UCHAR)(Value >> 8);
}

static
USHORT
MrvlAssocGetLe16(
    _In_ const UCHAR *Source)
{
    return (USHORT)(Source[0] | (Source[1] << 8));
}

NTSTATUS
MrvlAssocBuildRsnIe(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ UCHAR GroupSuite,
    _In_ UCHAR PairwiseSuite,
    _In_ UCHAR AkmSuite,
    _Out_ PULONG Length)
{
    static const UCHAR Oui[3] = { 0x00, 0x0F, 0xAC };

    ASSERT(Buffer != NULL);
    ASSERT(Length != NULL);

    *Length = 0;
    if (BufferLength < MRVL_RSN_IE_LENGTH)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }
    if ((GroupSuite != MRVL_RSN_SUITE_TKIP && GroupSuite != MRVL_RSN_SUITE_CCMP) ||
        (PairwiseSuite != MRVL_RSN_SUITE_TKIP && PairwiseSuite != MRVL_RSN_SUITE_CCMP) ||
        AkmSuite != MRVL_RSN_AKM_PSK)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Buffer[0] = MRVL_IE_RSN;
    Buffer[1] = MRVL_RSN_IE_LENGTH - 2;
    MrvlAssocPutLe16(Buffer + 2, 1);
    RtlCopyMemory(Buffer + 4, Oui, sizeof(Oui));
    Buffer[7] = GroupSuite;
    MrvlAssocPutLe16(Buffer + 8, 1);
    RtlCopyMemory(Buffer + 10, Oui, sizeof(Oui));
    Buffer[13] = PairwiseSuite;
    MrvlAssocPutLe16(Buffer + 14, 1);
    RtlCopyMemory(Buffer + 16, Oui, sizeof(Oui));
    Buffer[19] = AkmSuite;
    MrvlAssocPutLe16(Buffer + 20, 0);
    *Length = MRVL_RSN_IE_LENGTH;
    return STATUS_SUCCESS;
}

static
BOOLEAN
MrvlAssocCardHasRate(
    _In_ UCHAR Rate)
{
    ULONG i;

    for (i = 0; i < sizeof(MrvlAssocCardRates); i++)
    {
        if ((MrvlAssocCardRates[i] & 0x7F) == (Rate & 0x7F))
        {
            return TRUE;
        }
    }
    return FALSE;
}

static
ULONG
MrvlAssocCommonRates(
    _In_ const MRVL_BSS_ENTRY *Bss,
    _Out_writes_(MRVL_ASSOC_MAX_RATES) PUCHAR Rates)
{
    ULONG Offset = 0;
    ULONG Count = 0;

    while (Bss->IeLength - Offset >= 2)
    {
        UCHAR Id = Bss->Ie[Offset];
        ULONG ElementLength = Bss->Ie[Offset + 1];
        ULONG i;

        if (ElementLength > Bss->IeLength - Offset - 2)
        {
            break;
        }
        if (Id == MRVL_IE_SUPPORTED_RATES || Id == MRVL_IE_EXTENDED_RATES)
        {
            for (i = 0; i < ElementLength && Count < MRVL_ASSOC_MAX_RATES; i++)
            {
                UCHAR Rate = Bss->Ie[Offset + 2 + i];

                if (MrvlAssocCardHasRate(Rate))
                {
                    Rates[Count++] = Rate;
                }
            }
        }
        Offset += 2 + ElementLength;
    }
    return Count;
}

NTSTATUS
MrvlAssocBuild(
    _Out_writes_bytes_(BufferLength) PUCHAR Buffer,
    _In_ ULONG BufferLength,
    _In_ const MRVL_BSS_ENTRY *Bss,
    _In_reads_bytes_opt_(RsnLength) const UCHAR *RsnIe,
    _In_ ULONG RsnLength,
    _Out_ PULONG Length)
{
    UCHAR Rates[MRVL_ASSOC_MAX_RATES];
    ULONG RateCount;
    ULONG Needed;
    ULONG Offset;

    ASSERT(Buffer != NULL);
    ASSERT(Bss != NULL);
    ASSERT(Length != NULL);

    *Length = 0;
    if (Bss->SsidLength > MRVL_SCAN_MAX_SSID_LENGTH ||
        Bss->Channel == 0 ||
        Bss->IeLength > MRVL_BSS_MAX_IE_LENGTH ||
        (RsnLength != 0 && (RsnIe == NULL || RsnLength < 2 || RsnIe[0] != MRVL_IE_RSN ||
                            RsnLength != (ULONG)RsnIe[1] + 2)))
    {
        return STATUS_INVALID_PARAMETER;
    }

    RateCount = MrvlAssocCommonRates(Bss, Rates);
    if (RateCount == 0)
    {
        return STATUS_NOT_SUPPORTED;
    }

    Needed = MRVL_ASSOC_FIXED_LEN +
             MRVL_TLV_HDR_LEN + Bss->SsidLength +
             MRVL_TLV_HDR_LEN + 1 +
             MRVL_TLV_HDR_LEN + 6 +
             MRVL_TLV_HDR_LEN + RateCount +
             MRVL_TLV_HDR_LEN + 2 +
             MRVL_TLV_HDR_LEN + MRVL_SCAN_CHAN_ENTRY_LEN;
    if (RsnLength != 0)
    {
        Needed += MRVL_TLV_HDR_LEN + RsnLength - 2;
    }
    if (Needed > MRVL_CMD_MAX_BODY)
    {
        return STATUS_INVALID_PARAMETER;
    }
    if (BufferLength < Needed)
    {
        return STATUS_BUFFER_TOO_SMALL;
    }

    RtlZeroMemory(Buffer, Needed);
    RtlCopyMemory(Buffer, Bss->Bssid, MRVL_ADDRESS_LENGTH);
    MrvlAssocPutLe16(Buffer + 6, (USHORT)(Bss->Capability & MRVL_ASSOC_CAP_MASK));
    MrvlAssocPutLe16(Buffer + 8, MRVL_ASSOC_LISTEN_INTERVAL);
    MrvlAssocPutLe16(Buffer + 10, Bss->BeaconPeriod);
    Offset = MRVL_ASSOC_FIXED_LEN;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_SSID);
    MrvlAssocPutLe16(Buffer + Offset + 2, Bss->SsidLength);
    RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, Bss->Ssid, Bss->SsidLength);
    Offset += MRVL_TLV_HDR_LEN + Bss->SsidLength;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_PHY_DS);
    MrvlAssocPutLe16(Buffer + Offset + 2, 1);
    Buffer[Offset + MRVL_TLV_HDR_LEN] = Bss->Channel;
    Offset += MRVL_TLV_HDR_LEN + 1;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_CF);
    MrvlAssocPutLe16(Buffer + Offset + 2, 6);
    Offset += MRVL_TLV_HDR_LEN + 6;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_SUPPORTED_RATES);
    MrvlAssocPutLe16(Buffer + Offset + 2, (USHORT)RateCount);
    RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, Rates, RateCount);
    Offset += MRVL_TLV_HDR_LEN + RateCount;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_AUTH_TYPE);
    MrvlAssocPutLe16(Buffer + Offset + 2, 2);
    MrvlAssocPutLe16(Buffer + Offset + MRVL_TLV_HDR_LEN, MRVL_ASSOC_AUTH_OPEN);
    Offset += MRVL_TLV_HDR_LEN + 2;

    MrvlAssocPutLe16(Buffer + Offset, MRVL_TLV_CHANLIST);
    MrvlAssocPutLe16(Buffer + Offset + 2, MRVL_SCAN_CHAN_ENTRY_LEN);
    Buffer[Offset + MRVL_TLV_HDR_LEN] =
        Bss->Channel > MRVL_ASSOC_BAND_2GHZ_LAST_CH ? MRVL_SCAN_BAND_5GHZ : MRVL_SCAN_BAND_2GHZ;
    Buffer[Offset + MRVL_TLV_HDR_LEN + 1] = Bss->Channel;
    Offset += MRVL_TLV_HDR_LEN + MRVL_SCAN_CHAN_ENTRY_LEN;

    if (RsnLength != 0)
    {
        MrvlAssocPutLe16(Buffer + Offset, MRVL_IE_RSN);
        MrvlAssocPutLe16(Buffer + Offset + 2, (USHORT)(RsnLength - 2));
        RtlCopyMemory(Buffer + Offset + MRVL_TLV_HDR_LEN, RsnIe + 2, RsnLength - 2);
        Offset += MRVL_TLV_HDR_LEN + RsnLength - 2;
    }

    ASSERT(Offset == Needed);
    *Length = Offset;
    return STATUS_SUCCESS;
}

NTSTATUS
MrvlAssocParse(
    _In_reads_bytes_(Length) const UCHAR *Body,
    _In_ ULONG Length,
    _Out_ PUSHORT Capability,
    _Out_ PUSHORT StatusCode,
    _Out_ PUSHORT Aid,
    _Outptr_result_bytebuffer_(*IeLength) const UCHAR **Ie,
    _Out_ PULONG IeLength)
{
    ASSERT(Body != NULL);
    ASSERT(Capability != NULL);
    ASSERT(StatusCode != NULL);
    ASSERT(Aid != NULL);
    ASSERT(Ie != NULL);
    ASSERT(IeLength != NULL);

    *Capability = 0;
    *StatusCode = 0;
    *Aid = 0;
    *Ie = NULL;
    *IeLength = 0;

    if (Length < MRVL_ASSOC_RSP_FIXED_LEN)
    {
        return STATUS_DEVICE_PROTOCOL_ERROR;
    }
    *Capability = MrvlAssocGetLe16(Body);
    *StatusCode = MrvlAssocGetLe16(Body + 2);
    *Aid = (USHORT)(MrvlAssocGetLe16(Body + 4) & MRVL_ASSOC_AID_MASK);
    *Ie = Body + MRVL_ASSOC_RSP_FIXED_LEN;
    *IeLength = Length - MRVL_ASSOC_RSP_FIXED_LEN;
    return STATUS_SUCCESS;
}
