/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell association command construction and response parsing
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include "t_pre.h"

#define MRVL_CMD_MAX_BODY 2296
#define MRVL_TLV_HDR_LEN 4
#include "scan.h"
#include "assoc.h"

static const UCHAR MrvlAssocCardRates[] = MRVL_SCAN_RATES_INIT;
#include "mrvlwifi_assoc_code.h"

static USHORT Le16(const UCHAR *P) { return (USHORT)(P[0] | (P[1] << 8)); }

int main(void)
{
    static MRVL_BSS_ENTRY Bss;
    UCHAR Buf[512], Rsn[64];
    UCHAR Ies[] = { 0, 3, 'a', 'b', 'c', 1, 8, 0x82, 0x84, 0x8B, 0x96, 0x24, 0x30, 0x48, 0x6C, 3, 1, 6, 50, 4, 0x0C, 0x12, 0x18, 0x60 };
    const UCHAR *Ie;
    ULONG Len, RsnLen, IeLen, Off;
    USHORT Cap, St, Aid;
    NTSTATUS S;

    memset(&Bss, 0, sizeof(Bss));
    memcpy(Bss.Bssid, "\x24\x79\xef\x42\x77\x02", 6);
    Bss.Capability = 0xFFFF;
    Bss.BeaconPeriod = 100;
    Bss.Channel = 6;
    Bss.SsidLength = 3;
    memcpy(Bss.Ssid, "abc", 3);
    memcpy(Bss.Ie, Ies, sizeof(Ies));
    Bss.IeLength = sizeof(Ies);

    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    CHECK(S == STATUS_SUCCESS && RsnLen == 22);
    CHECK(Rsn[0] == 48 && Rsn[1] == 20 && Le16(Rsn + 2) == 1);
    CHECK(memcmp(Rsn + 4, "\x00\x0f\xac\x04", 4) == 0 && Le16(Rsn + 8) == 1);
    CHECK(memcmp(Rsn + 10, "\x00\x0f\xac\x04", 4) == 0 && Le16(Rsn + 14) == 1);
    CHECK(memcmp(Rsn + 16, "\x00\x0f\xac\x02", 4) == 0 && Le16(Rsn + 20) == 0);
    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_TKIP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    CHECK(S == STATUS_SUCCESS && Rsn[7] == 2 && Rsn[13] == 4);
    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), 9, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    CHECK(S == STATUS_INVALID_PARAMETER && RsnLen == 0);
    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), 4, 4, 1, &RsnLen);
    CHECK(S == STATUS_INVALID_PARAMETER);
    S = MrvlAssocBuildRsnIe(Rsn, 21, 4, 4, 2, &RsnLen);
    CHECK(S == STATUS_BUFFER_TOO_SMALL && RsnLen == 0);

    S = MrvlAssocBuildRsnIe(Rsn, sizeof(Rsn), MRVL_RSN_SUITE_CCMP, MRVL_RSN_SUITE_CCMP, MRVL_RSN_AKM_PSK, &RsnLen);
    CHECK(S == STATUS_SUCCESS && RsnLen == 22);

    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, &Len);
    CHECK(S == STATUS_SUCCESS);
    CHECK(memcmp(Buf, Bss.Bssid, 6) == 0);
    CHECK(Le16(Buf + 6) == (0xFFFF & 0x25FF));
    CHECK(Le16(Buf + 8) == 10 && Le16(Buf + 10) == 100 && Buf[12] == 0);
    Off = 13;
    CHECK(Le16(Buf + Off) == 0 && Le16(Buf + Off + 2) == 3 && memcmp(Buf + Off + 4, "abc", 3) == 0);
    Off += 4 + 3;
    CHECK(Le16(Buf + Off) == 3 && Le16(Buf + Off + 2) == 1 && Buf[Off + 4] == 6);
    Off += 5;
    CHECK(Le16(Buf + Off) == 4 && Le16(Buf + Off + 2) == 6);
    for (IeLen = 0; IeLen < 6; IeLen++) CHECK(Buf[Off + 4 + IeLen] == 0);
    Off += 10;
    CHECK(Le16(Buf + Off) == 1 && Le16(Buf + Off + 2) == 12);
    CHECK(memcmp(Buf + Off + 4, "\x82\x84\x8B\x96\x24\x30\x48\x6C\x0C\x12\x18\x60", 12) == 0);
    Off += 4 + 12;
    CHECK(Le16(Buf + Off) == 0x011F && Le16(Buf + Off + 2) == 2 && Le16(Buf + Off + 4) == 0);
    Off += 6;
    CHECK(Le16(Buf + Off) == 0x0101 && Le16(Buf + Off + 2) == 7);
    CHECK(Buf[Off + 4] == 0 && Buf[Off + 5] == 6);
    Off += 4 + 7;
    CHECK(Off == Len);

    Bss.Channel = 149;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, &Len);
    CHECK(S == STATUS_SUCCESS);
    CHECK(Buf[Len - 24 - 7] == 1 && Buf[Len - 24 - 6] == 149);
    CHECK(Le16(Buf + Len - 24) == 48 && Le16(Buf + Len - 22) == 20 && memcmp(Buf + Len - 20, Rsn + 2, 20) == 0);

    S = MrvlAssocBuild(Buf, 20, &Bss, NULL, 0, &Len);
    CHECK(S == STATUS_BUFFER_TOO_SMALL && Len == 0);
    Bss.Channel = 0;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    Bss.Channel = 6;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, 5, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);
    Rsn[0] = 0xDD;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, Rsn, RsnLen, &Len);
    CHECK(S == STATUS_INVALID_PARAMETER);

    Bss.Ie[0] = 99;
    Bss.IeLength = 2;
    Bss.Ie[1] = 0;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, &Len);
    CHECK(S == STATUS_NOT_SUPPORTED && Len == 0);
    Bss.Ie[0] = 1;
    Bss.Ie[1] = 3;
    Bss.IeLength = 3;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, &Len);
    CHECK(S == STATUS_NOT_SUPPORTED);
    Bss.Ie[0] = 1; Bss.Ie[1] = 2; Bss.Ie[2] = 0x02; Bss.Ie[3] = 0x03; Bss.IeLength = 4;
    S = MrvlAssocBuild(Buf, sizeof(Buf), &Bss, NULL, 0, &Len);
    CHECK(S == STATUS_SUCCESS);

    {
        UCHAR Rsp[] = { 0x31, 0x04, 0x00, 0x00, 0x01, 0xC0, 1, 2, 3 };

        S = MrvlAssocParse(Rsp, sizeof(Rsp), &Cap, &St, &Aid, &Ie, &IeLen);
        CHECK(S == STATUS_SUCCESS && Cap == 0x0431 && St == 0 && Aid == 1 && IeLen == 3 && Ie == Rsp + 6);
        Rsp[2] = 0x11; Rsp[3] = 0x00;
        S = MrvlAssocParse(Rsp, 6, &Cap, &St, &Aid, &Ie, &IeLen);
        CHECK(S == STATUS_SUCCESS && St == 0x11 && IeLen == 0);
        S = MrvlAssocParse(Rsp, 5, &Cap, &St, &Aid, &Ie, &IeLen);
        CHECK(S == STATUS_DEVICE_PROTOCOL_ERROR && Ie == NULL && IeLen == 0 && St == 0);
    }

    printf("%d checks, %d failures\n", Checks, Failures);
    return Failures ? 1 : 0;
}
