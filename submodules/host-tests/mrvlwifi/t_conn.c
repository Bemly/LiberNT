/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Marvell miniport connection state: firmware disconnect events, OID connect/disconnect and key requests
 * COPYRIGHT:   Copyright 2026 LiberNT
 */
#include <pthread.h>
#include "t_pre.h"

#define NTAPI
#define _Inout_updates_(x)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define NT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#define NT_ERROR(s) ((ULONG)(s) >> 30 == 3)
#define NDEBUG
#define DPRINT(...) ((void)0)
#define DPRINT1(...) ((void)0)
#define STATUS_UNSUCCESSFUL ((NTSTATUS)0xC0000001)
#define RtlSecureZeroMemory(d, n) memset((d), 0, (n))
#define RtlEqualMemory(a, b, n) (memcmp((a), (b), (n)) == 0)
#define InterlockedOr(p, v) __atomic_fetch_or((p), (v), __ATOMIC_SEQ_CST)
#define InterlockedAnd(p, v) __atomic_fetch_and((p), (v), __ATOMIC_SEQ_CST)

typedef int NDIS_STATUS;
typedef void *NDIS_HANDLE;
typedef ULONG NDIS_OID;
typedef enum { NdisRequestQueryInformation, NdisRequestSetInformation, NdisRequestQueryStatistics, NdisRequestMethod = 12 } NDIS_REQUEST_TYPE;
typedef struct _NDIS_OID_REQUEST
{
    NDIS_REQUEST_TYPE RequestType;
    union
    {
        struct { NDIS_OID Oid; PVOID InformationBuffer; ULONG InformationBufferLength; ULONG BytesWritten; ULONG BytesNeeded; } QUERY_INFORMATION;
        struct { NDIS_OID Oid; PVOID InformationBuffer; ULONG InformationBufferLength; ULONG BytesRead; ULONG BytesNeeded; } SET_INFORMATION;
        struct { NDIS_OID Oid; PVOID InformationBuffer; ULONG InputBufferLength; ULONG OutputBufferLength; ULONG MethodId; ULONG BytesWritten; ULONG BytesRead; ULONG BytesNeeded; } METHOD_INFORMATION;
    } DATA;
} NDIS_OID_REQUEST, *PNDIS_OID_REQUEST;
typedef struct { int Held; } NDIS_SPIN_LOCK;
typedef struct { pthread_mutex_t M; } KMUTEX;
typedef ULONG KIRQL;
enum { Executive, KernelMode };
#define PASSIVE_LEVEL 0
typedef void (*NDIS_IO_WORKITEM_ROUTINE)(PVOID, NDIS_HANDLE);

/* Values from the Windows SDK and WDK: windot11.h, ndis.h, ntddndis.h */
#define NDIS_STATUS_SUCCESS                     ((NDIS_STATUS)0x00000000L)
#define NDIS_STATUS_PENDING                     ((NDIS_STATUS)0x00000103L)
#define NDIS_STATUS_NOT_ACCEPTED                ((NDIS_STATUS)0x00010003L)
#define NDIS_STATUS_INVALID_STATE               ((NDIS_STATUS)0xC0000184L)
#define NDIS_STATUS_DOT11_MEDIA_IN_USE          ((NDIS_STATUS)0xC0232001L)
#define NDIS_STATUS_LINK_STATE                  ((NDIS_STATUS)0x40010017L)
#define NDIS_STATUS_DOT11_DISASSOCIATION        ((NDIS_STATUS)0x40030008L)
#define NDIS_STATUS_BUFFER_OVERFLOW             ((NDIS_STATUS)0x80000005L)
#define NDIS_STATUS_NOT_SUPPORTED               ((NDIS_STATUS)0xC00000BBL)
#define NDIS_STATUS_RESET_IN_PROGRESS           ((NDIS_STATUS)0xC001000DL)
#define NDIS_STATUS_INVALID_LENGTH              ((NDIS_STATUS)0xC0010014L)
#define NDIS_STATUS_INVALID_DATA                ((NDIS_STATUS)0xC0010015L)
#define OID_DOT11_NDIS_START                    0x0D010300
#define OID_DOT11_RESET_REQUEST                 (OID_DOT11_NDIS_START + 16)
#define OID_DOT11_ENUM_BSS_LIST                 0x0E010179
#define DOT11_STATUS_RESET_CONFIRM              4
#define DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG      0x00000001U
#define DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG      0x00000002U
#define DOT11_AUTH_ALGO_80211_OPEN              1
#define DOT11_AUTH_ALGO_RSNA_PSK                7
#define DOT11_CIPHER_ALGO_NONE                  0x00
#define DOT11_ASSOC_STATUS_UNREACHABLE          0x00000002U
#define DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS  0x00000007U
#define DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED 0x00010000U
#define DOT11_ASSOC_STATUS_PEER_DISASSOCIATED   0x00020000U
#define DOT11_CIPHER_ALGO_WEP40                 0x01
#define DOT11_CIPHER_ALGO_TKIP                  0x02
#define DOT11_CIPHER_ALGO_CCMP                  0x04
#define NDIS_OBJECT_TYPE_DEFAULT                0x80
#define NDIS_LINK_STATE_REVISION_1              1
#define DOT11_DISASSOCIATION_PARAMETERS_REVISION_1 1
#define NDIS_LINK_SPEED_UNKNOWN                 ((ULONG64)-1)
typedef unsigned long long ULONG64;
typedef enum { MediaConnectStateUnknown, MediaConnectStateConnected, MediaConnectStateDisconnected } NDIS_MEDIA_CONNECT_STATE;
typedef enum { MediaDuplexStateUnknown, MediaDuplexStateHalf, MediaDuplexStateFull } NDIS_MEDIA_DUPLEX_STATE;
typedef struct { UCHAR Type, Revision; USHORT Size; } NDIS_OBJECT_HEADER;
typedef struct
{
    NDIS_OBJECT_HEADER Header;
    NDIS_MEDIA_CONNECT_STATE MediaConnectState;
    NDIS_MEDIA_DUPLEX_STATE MediaDuplexState;
    ULONG64 XmitLinkSpeed;
    ULONG64 RcvLinkSpeed;
} NDIS_LINK_STATE;
typedef struct
{
    NDIS_OBJECT_HEADER Header;
    UCHAR MacAddr[6];
    ULONG uReason;
} DOT11_DISASSOCIATION_PARAMETERS;
typedef enum { dot11_reset_type_phy = 1, dot11_reset_type_mac, dot11_reset_type_phy_and_mac } DOT11_RESET_TYPE;
typedef struct
{
    DOT11_RESET_TYPE dot11ResetType;
    UCHAR dot11MacAddress[6];
    BOOLEAN bSetDefaultMIB;
} DOT11_RESET_REQUEST, *PDOT11_RESET_REQUEST;
typedef struct
{
    ULONG uStatusType;
    NDIS_STATUS ndisStatus;
} DOT11_STATUS_INDICATION, *PDOT11_STATUS_INDICATION;

#include "fwdl.h"
#include "cmd.h"
#define MRVL_TLV_HDR_LEN 4
#include "key.h"
#include "frame.h"
#include "mrvlwifi_conn_defs.h"

typedef struct _MRVL_ADAPTER
{
    NDIS_SPIN_LOCK Lock;
    UCHAR CurrentAddress[MRVL_ADDRESS_LENGTH];
    PNDIS_OID_REQUEST PendingScan;
    volatile LONG EventFlags;
    KMUTEX EventLock;
    ULONG DisconnectEvent;
    USHORT DisconnectReason;
    ULONG DesiredSsidLength;
    BOOLEAN HasDesiredBssid;
    ULONG AuthAlgorithm;
    ULONG UnicastCipher;
    ULONG MulticastCipher;
    ULONG DefaultKeyId;
    BOOLEAN Associated;
    UCHAR ConnectedBssid[MRVL_ADDRESS_LENGTH];
    PNDIS_OID_REQUEST PendingConnect;
    ULONG AutoConfigEnabled;
} MRVL_ADAPTER, *PMRVL_ADAPTER;

static void NdisAcquireSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 0); L->Held = 1; }
static void NdisReleaseSpinLock(NDIS_SPIN_LOCK *L) { CHECK(L->Held == 1); L->Held = 0; }

/* Explicit rendezvous points for the reset/event race: the test waits only on these, never on time. */
static pthread_mutex_t SyncLock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t SyncCond = PTHREAD_COND_INITIALIZER;
static int InIndication, IndicationGo, ResetBlocked, ResetDone;
static __thread int IsServiceThread, IsResetThread;

static void Signal(int *Flag) { pthread_mutex_lock(&SyncLock); *Flag = 1; pthread_cond_broadcast(&SyncCond); pthread_mutex_unlock(&SyncLock); }
static void WaitFor(int *Flag) { pthread_mutex_lock(&SyncLock); while (!*Flag) pthread_cond_wait(&SyncCond, &SyncLock); pthread_mutex_unlock(&SyncLock); }
static void WaitEither(int *A, int *B) { pthread_mutex_lock(&SyncLock); while (!*A && !*B) pthread_cond_wait(&SyncCond, &SyncLock); pthread_mutex_unlock(&SyncLock); }
static int Read(int *Flag) { int V; pthread_mutex_lock(&SyncLock); V = *Flag; pthread_mutex_unlock(&SyncLock); return V; }

static KIRQL KeGetCurrentIrql(void) { return PASSIVE_LEVEL; }
static NTSTATUS WaitMutex(KMUTEX *M)
{
    if (pthread_mutex_trylock(&M->M) != 0)
    {
        if (IsResetThread)
            Signal(&ResetBlocked);
        pthread_mutex_lock(&M->M);
    }
    return STATUS_SUCCESS;
}
#define KeWaitForSingleObject(o, r, m, a, t) WaitMutex(o)
static LONG KeReleaseMutex(KMUTEX *M, BOOLEAN Wait) { (void)Wait; pthread_mutex_unlock(&M->M); return 0; }

/* Recorded side effects */
static ULONG Disassociations, LinkUps, LinkDowns, Wakes, Commands, QueueCalls;
static ULONG LastReason;
static int DisassociatedAfterReset;
static UCHAR LastMac[6];
static USHORT LastCmd;
static UCHAR LastBody[64];
static ULONG LastBodyLength;
static NTSTATUS CommandResult;
static BOOLEAN QueueResult;
static BOOLEAN LockHeldAtQueue;
static MRVL_ADAPTER Adapter;

static VOID MrvlIndicateDot11Status(PMRVL_ADAPTER A, NDIS_STATUS Code, PVOID Buffer, ULONG Size)
{
    CHECK(A->Lock.Held == 0);
    if (Code == NDIS_STATUS_DOT11_DISASSOCIATION)
    {
        DOT11_DISASSOCIATION_PARAMETERS *P = Buffer;
        if (IsServiceThread)
        {
            Signal(&InIndication);
            WaitFor(&IndicationGo);
        }
        DisassociatedAfterReset = Read(&ResetDone);
        CHECK(Size == sizeof(*P));
        CHECK(P->Header.Size == sizeof(*P));
        Disassociations++;
        LastReason = P->uReason;
        memcpy(LastMac, P->MacAddr, 6);
    }
    else if (Code == NDIS_STATUS_LINK_STATE)
    {
        NDIS_LINK_STATE *L = Buffer;
        CHECK(Size == sizeof(*L));
        if (L->MediaConnectState == MediaConnectStateConnected)
            LinkUps++;
        else
            LinkDowns++;
    }
    else
    {
        CHECK(!"unexpected indication");
    }
}

static NTSTATUS MrvlCmdExchange(PMRVL_ADAPTER A, USHORT CmdId, const UCHAR *Body, ULONG BodyLength,
                                PUCHAR Response, ULONG ResponseCapacity, PULONG ResponseLength)
{
    (void)Response; (void)ResponseCapacity; (void)ResponseLength;
    CHECK(A->Lock.Held == 0);
    CHECK(BodyLength <= sizeof(LastBody));
    Commands++;
    LastCmd = CmdId;
    LastBodyLength = BodyLength;
    memcpy(LastBody, Body, BodyLength);
    return CommandResult;
}

static VOID MrvlIoWake(PMRVL_ADAPTER A) { (void)A; Wakes++; }
static VOID MrvlConnectWorker(PVOID Context, NDIS_HANDLE WorkItem) { (void)Context; (void)WorkItem; }
static BOOLEAN MrvlQueueWorkItem(PMRVL_ADAPTER A, NDIS_IO_WORKITEM_ROUTINE Routine, PVOID Context)
{
    CHECK(Routine == MrvlConnectWorker);
    CHECK(Context == A);
    LockHeldAtQueue = A->Lock.Held;
    QueueCalls++;
    return QueueResult;
}

#define OTHER_OID_STATUS ((NDIS_STATUS)0x12345678)
static ULONG FailedSendCalls, OtherOidCalls;
static NDIS_STATUS FailedSendStatus;
static VOID MrvlIoFailQueuedSends(PMRVL_ADAPTER A, NDIS_STATUS Status)
{
    CHECK(A->Lock.Held == 0);
    FailedSendCalls++;
    FailedSendStatus = Status;
}
static NDIS_STATUS MrvlOidQuery(PMRVL_ADAPTER A, PNDIS_OID_REQUEST R) { (void)A; (void)R; OtherOidCalls++; return OTHER_OID_STATUS; }
static NDIS_STATUS MrvlOidSet(PMRVL_ADAPTER A, PNDIS_OID_REQUEST R) { (void)A; (void)R; OtherOidCalls++; return OTHER_OID_STATUS; }
static NDIS_STATUS MrvlOidEnumBssList(PMRVL_ADAPTER A, PNDIS_OID_REQUEST R) { (void)A; (void)R; OtherOidCalls++; return OTHER_OID_STATUS; }

#include "mrvlwifi_conn_frame.h"
#include "mrvlwifi_conn_key.h"
#include "mrvlwifi_conn_conn.h"
#include "mrvlwifi_conn_io.h"
#include "mrvlwifi_conn_oid.h"

static const UCHAR Bssid[6] = { 0x02, 0x11, 0x22, 0x33, 0x44, 0x55 };
static const UCHAR Station[6] = { 0x02, 0x66, 0x77, 0x88, 0x99, 0xAA };

static void Reset(BOOLEAN Associated)
{
    memset(&Adapter, 0, sizeof(Adapter));
    pthread_mutex_init(&Adapter.EventLock.M, NULL);
    Adapter.Associated = Associated;
    Adapter.DesiredSsidLength = 4;
    memcpy(Adapter.ConnectedBssid, Bssid, 6);
    memcpy(Adapter.CurrentAddress, Station, 6);
    Disassociations = LinkUps = LinkDowns = Wakes = Commands = QueueCalls = 0;
    FailedSendCalls = OtherOidCalls = 0;
    FailedSendStatus = NDIS_STATUS_SUCCESS;
    LastReason = 0;
    memset(LastMac, 0, 6);
    CommandResult = STATUS_SUCCESS;
    QueueResult = TRUE;
}

/* SDIO event packet: length, type, LE32 event cause, then the event body, whose first LE16 is the 802.11 reason code
 * for the disconnect events (mwifiex sta_event.c and Marvell's mlan_sta_event.c read it there). */
static ULONG MakeEventReason(UCHAR *P, ULONG Id, USHORT Reason)
{
    memset(P, 0, 16);
    P[0] = 12;
    P[2] = MRVL_SDIO_TYPE_EVENT;
    P[4] = (UCHAR)Id;
    P[5] = (UCHAR)(Id >> 8);
    P[8] = (UCHAR)Reason;
    P[9] = (UCHAR)(Reason >> 8);
    return 12;
}

static ULONG MakeEvent(UCHAR *P, ULONG Id)
{
    return MakeEventReason(P, Id, 0);
}

/* Each firmware disconnect event gives one disassociation with its reason and one link-down, and only once. A
 * deauthentication or disassociation carries the AP's reason code in the low 16 bits (DOT11_ASSOC_STATUS codes). */
static void TestEvents(void)
{
    static const struct { ULONG Id; USHORT Code; ULONG Reason; } Cases[] = {
        { MRVL_EVENT_LINK_LOST, 0x0001, DOT11_ASSOC_STATUS_UNREACHABLE },
        { MRVL_EVENT_DEAUTHENTICATED, 0x0007, DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007 },
        { MRVL_EVENT_DEAUTHENTICATED, 0x0102, DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0102 },
        { MRVL_EVENT_DISASSOCIATED, 0x0008, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0008 },
        { MRVL_EVENT_DISASSOCIATED, 0xFFFF, DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0xFFFF },
    };
    UCHAR Packet[16];
    ULONG i;

    for (i = 0; i < sizeof(Cases) / sizeof(Cases[0]); i++)
    {
        Reset(TRUE);
        MrvlIoHandleEvent(&Adapter, Packet, MakeEventReason(Packet, Cases[i].Id, Cases[i].Code));
        CHECK(Adapter.Associated == FALSE);
        CHECK(Adapter.EventFlags == MRVL_EVT_DISCONNECT);
        CHECK(Wakes == 1);
        CHECK(Disassociations == 0);
        MrvlIoHandleEvent(&Adapter, Packet, MakeEvent(Packet, Cases[i].Id));
        MrvlIoProcessEvents(&Adapter);
        CHECK(Adapter.EventFlags == 0);
        CHECK(Disassociations == 1);
        CHECK(LastReason == Cases[i].Reason);
        CHECK(memcmp(LastMac, Bssid, 6) == 0);
        CHECK(LinkDowns == 1);
        CHECK(LinkUps == 0);
        MrvlIoProcessEvents(&Adapter);
        CHECK(Disassociations == 1);
        CHECK(LinkDowns == 1);
    }

    /* A deauthentication event with no body reports reason 0. */
    Reset(TRUE);
    MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007);
    Packet[0] = 8;
    MrvlIoHandleEvent(&Adapter, Packet, 8);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED);

    /* The reason of an earlier connection does not leak into the next one. */
    Reset(TRUE);
    MrvlIoHandleEvent(&Adapter, Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x000F));
    MrvlIoProcessEvents(&Adapter);
    Adapter.Associated = TRUE;
    MrvlIoHandleEvent(&Adapter, Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 2);
    CHECK(LastReason == DOT11_ASSOC_STATUS_UNREACHABLE);
    Adapter.Associated = TRUE;
    MrvlIoHandleEvent(&Adapter, Packet, MakeEventReason(Packet, MRVL_EVENT_DISASSOCIATED, 0x0004));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 3);
    CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DISASSOCIATED | 0x0004));

    /* Not associated: an event changes nothing. */
    Reset(FALSE);
    MrvlIoHandleEvent(&Adapter, Packet, MakeEvent(Packet, MRVL_EVENT_LINK_LOST));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(Adapter.EventFlags == 0);

    /* Unknown or malformed events leave the connection alone. */
    Reset(TRUE);
    MrvlIoHandleEvent(&Adapter, Packet, MakeEvent(Packet, 0x77));
    Packet[2] = MRVL_SDIO_TYPE_CMD;
    MrvlIoHandleEvent(&Adapter, Packet, 12);
    MakeEvent(Packet, MRVL_EVENT_LINK_LOST);
    MrvlIoHandleEvent(&Adapter, Packet, 7);
    Packet[0] = 40;
    MrvlIoHandleEvent(&Adapter, Packet, 12);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Adapter.Associated == TRUE);
    CHECK(Adapter.EventFlags == 0);
    CHECK(Disassociations == 0);
}

/* OID disconnect: deauthenticate the connected BSS with reason 3, indicate once; a firmware event that follows the
 * OID adds nothing; disconnecting while not associated fails with no side effect. */
static void TestDisconnect(void)
{
    UCHAR Packet[16];

    Reset(TRUE);
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    CHECK(Adapter.Associated == FALSE);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    CHECK(LastBodyLength == 8);
    CHECK(memcmp(LastBody, Bssid, 6) == 0);
    CHECK(LastBody[6] == MRVL_REASON_LEAVING && LastBody[7] == 0);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    CHECK(memcmp(LastMac, Bssid, 6) == 0);
    CHECK(LinkDowns == 1);
    MrvlIoHandleEvent(&Adapter, Packet, MakeEvent(Packet, MRVL_EVENT_DEAUTHENTICATED));
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);
    CHECK(LinkDowns == 1);

    /* The firmware refusing the deauthentication still ends the connection on the host side. */
    Reset(TRUE);
    CommandResult = STATUS_UNSUCCESSFUL;
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_SUCCESS);
    CHECK(Adapter.Associated == FALSE);
    CHECK(Disassociations == 1);
    CHECK(LinkDowns == 1);

    Reset(FALSE);
    CHECK(MrvlDisconnectRequest(&Adapter) == NDIS_STATUS_INVALID_STATE);
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
}

/* OID connect: refused without a desired SSID, while a connect is pending or while associated; a work item that cannot
 * be queued leaves no pending request behind. */
static void TestConnect(void)
{
    NDIS_OID_REQUEST R1, R2;

    Reset(FALSE);
    Adapter.DesiredSsidLength = 0;
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_INVALID_STATE);
    CHECK(QueueCalls == 0);
    CHECK(Adapter.PendingConnect == NULL);

    Reset(FALSE);
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_PENDING);
    CHECK(QueueCalls == 1);
    CHECK(LockHeldAtQueue == 0);
    CHECK(Adapter.PendingConnect == &R1);
    CHECK(MrvlConnectRequest(&Adapter, &R2) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    CHECK(QueueCalls == 1);
    CHECK(Adapter.PendingConnect == &R1);

    Reset(TRUE);
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_DOT11_MEDIA_IN_USE);
    CHECK(QueueCalls == 0);
    CHECK(Adapter.PendingConnect == NULL);

    Reset(FALSE);
    QueueResult = FALSE;
    CHECK(MrvlConnectRequest(&Adapter, &R1) == NDIS_STATUS_NOT_ACCEPTED);
    CHECK(QueueCalls == 1);
    CHECK(Adapter.PendingConnect == NULL);
}

/* Keys: CCMP and TKIP reach the firmware as KEY_MATERIAL, anything else is refused before a command is sent, and a
 * firmware failure is returned. */
static void TestKeys(void)
{
    UCHAR Key[32];

    memset(Key, 0x5A, sizeof(Key));
    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, FALSE, Key, MRVL_KEY_LEN_CCMP) == STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_KEY_MATERIAL);
    CHECK(LastBodyLength == 2 + MRVL_TLV_HDR_LEN + MRVL_KEY_FIXED_LEN + MRVL_KEY_LEN_CCMP);

    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, FALSE, DOT11_CIPHER_ALGO_TKIP, FALSE, Key, MRVL_KEY_LEN_TKIP) == STATUS_SUCCESS);
    CHECK(Commands == 1);
    CHECK(LastBodyLength == MRVL_KEY_BODY_MAX);

    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_WEP40, FALSE, Key, 5) == STATUS_NOT_SUPPORTED);
    CHECK(Commands == 0);

    Reset(TRUE);
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, FALSE, Key, 7) != STATUS_SUCCESS);
    CHECK(Commands == 0);

    Reset(TRUE);
    CommandResult = STATUS_UNSUCCESSFUL;
    CHECK(MrvlSetKey(&Adapter, TRUE, DOT11_CIPHER_ALGO_CCMP, TRUE, Key, MRVL_KEY_LEN_CCMP) == STATUS_UNSUCCESSFUL);
    CHECK(Commands == 1);
}

typedef union
{
    DOT11_RESET_REQUEST Request;
    DOT11_STATUS_INDICATION Confirm;
} RESET_BUFFER;

static NDIS_STATUS ResetMethod(RESET_BUFFER *B, DOT11_RESET_TYPE Type, const UCHAR *Mac, BOOLEAN SetDefaultMib,
                               ULONG InputLength, ULONG OutputLength, NDIS_OID_REQUEST *R)
{
    memset(B, 0, sizeof(*B));
    B->Request.dot11ResetType = Type;
    memcpy(B->Request.dot11MacAddress, Mac, 6);
    B->Request.bSetDefaultMIB = SetDefaultMib;
    memset(R, 0, sizeof(*R));
    R->RequestType = NdisRequestMethod;
    R->DATA.METHOD_INFORMATION.Oid = OID_DOT11_RESET_REQUEST;
    R->DATA.METHOD_INFORMATION.InformationBuffer = B;
    R->DATA.METHOD_INFORMATION.InputBufferLength = InputLength;
    R->DATA.METHOD_INFORMATION.OutputBufferLength = OutputLength;
    R->DATA.METHOD_INFORMATION.BytesWritten = 0xDEAD;
    R->DATA.METHOD_INFORMATION.BytesRead = 0xDEAD;
    R->DATA.METHOD_INFORMATION.BytesNeeded = 0xDEAD;
    return MrvlMiniportOidRequest(&Adapter, R);
}

static void SetMib(void)
{
    Adapter.HasDesiredBssid = TRUE;
    Adapter.AuthAlgorithm = DOT11_AUTH_ALGO_RSNA_PSK;
    Adapter.UnicastCipher = DOT11_CIPHER_ALGO_CCMP;
    Adapter.MulticastCipher = DOT11_CIPHER_ALGO_TKIP;
    Adapter.DefaultKeyId = 2;
    Adapter.AutoConfigEnabled = 0;
}

static void CheckMibKept(void)
{
    CHECK(Adapter.DesiredSsidLength == 4);
    CHECK(Adapter.HasDesiredBssid == TRUE);
    CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_RSNA_PSK);
    CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_CCMP);
    CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_TKIP);
    CHECK(Adapter.DefaultKeyId == 2);
    CHECK(Adapter.AutoConfigEnabled == 0);
}

static void CheckUntouched(void)
{
    CHECK(Adapter.Associated == TRUE);
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(FailedSendCalls == 0);
    CheckMibKept();
}

/* OID_DOT11_RESET_REQUEST is a method request (Native 802.11 OID reference): input DOT11_RESET_REQUEST, output the
 * DOT11_STATUS_INDICATION reset confirm in the same buffer, BytesRead the request size, BytesWritten left alone. The
 * station leaves its BSS with an OS disassociation indication, fails its queued sends with RESET_IN_PROGRESS and keeps
 * its MIB unless bSetDefaultMIB asks for the defaults. An ExtSTA station supports only the PHY and MAC reset. */
static void TestReset(void)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;

    /* nwifi's request while associated: phy_and_mac, the current address, MIB kept. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    CHECK(R.DATA.METHOD_INFORMATION.BytesWritten == 0);
    CHECK(OtherOidCalls == 0);
    CHECK(Adapter.Associated == FALSE);
    CHECK(Commands == 1);
    CHECK(LastCmd == MRVL_CMD_802_11_DEAUTHENTICATE);
    CHECK(Disassociations == 1);
    CHECK(LastReason == DOT11_ASSOC_STATUS_DISASSOCIATED_BY_OS);
    CHECK(memcmp(LastMac, Bssid, 6) == 0);
    CHECK(LinkDowns == 1);
    CHECK(FailedSendCalls == 1);
    CHECK(FailedSendStatus == NDIS_STATUS_RESET_IN_PROGRESS);
    CHECK(Adapter.Lock.Held == 0);
    CheckMibKept();

    /* The same request when the station already lost its BSS, the case nwifi meets before each connect. */
    Reset(FALSE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(R.DATA.METHOD_INFORMATION.BytesRead == sizeof(DOT11_RESET_REQUEST));
    CHECK(Commands == 0);
    CHECK(Disassociations == 0);
    CHECK(LinkDowns == 0);
    CHECK(FailedSendCalls == 1);
    CHECK(FailedSendStatus == NDIS_STATUS_RESET_IN_PROGRESS);
    CheckMibKept();

    /* bSetDefaultMIB: the MIB objects go back to their MiniportInitializeEx defaults. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(B.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(B.Confirm.ndisStatus == NDIS_STATUS_SUCCESS);
    CHECK(Disassociations == 1);
    CHECK(Adapter.DesiredSsidLength == 0);
    CHECK(Adapter.HasDesiredBssid == FALSE);
    CHECK(Adapter.AuthAlgorithm == DOT11_AUTH_ALGO_80211_OPEN);
    CHECK(Adapter.UnicastCipher == DOT11_CIPHER_ALGO_NONE);
    CHECK(Adapter.MulticastCipher == DOT11_CIPHER_ALGO_NONE);
    CHECK(Adapter.DefaultKeyId == 0);
    CHECK(Adapter.AutoConfigEnabled == (DOT11_PHY_AUTO_CONFIG_ENABLED_FLAG | DOT11_MAC_AUTO_CONFIG_ENABLED_FLAG));

    /* An output buffer too small for the confirm: BUFFER_OVERFLOW with the size needed, nothing reset. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request), sizeof(DOT11_STATUS_INDICATION) - 1, &R) ==
          NDIS_STATUS_BUFFER_OVERFLOW);
    CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_STATUS_INDICATION));
    CheckUntouched();

    /* An input shorter than the request: INVALID_LENGTH with the size needed, nothing reset. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, TRUE, sizeof(B.Request) - 1, sizeof(B), &R) == NDIS_STATUS_INVALID_LENGTH);
    CHECK(R.DATA.METHOD_INFORMATION.BytesNeeded == sizeof(DOT11_RESET_REQUEST));
    CheckUntouched();

    /* PHY-only, MAC-only and out-of-range reset types are refused. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CHECK(ResetMethod(&B, dot11_reset_type_mac, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CHECK(ResetMethod(&B, (DOT11_RESET_TYPE)0, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CHECK(ResetMethod(&B, (DOT11_RESET_TYPE)4, Station, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_INVALID_DATA);
    CheckUntouched();

    /* Another station address cannot be programmed: refused, nothing reset. */
    Reset(TRUE);
    SetMib();
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Bssid, TRUE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_NOT_SUPPORTED);
    CheckUntouched();

    /* Other requests keep their handlers. */
    Reset(TRUE);
    R.RequestType = NdisRequestMethod;
    R.DATA.METHOD_INFORMATION.Oid = OID_DOT11_ENUM_BSS_LIST;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == OTHER_OID_STATUS);
    R.DATA.METHOD_INFORMATION.Oid = OID_DOT11_NDIS_START;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == NDIS_STATUS_NOT_SUPPORTED);
    R.RequestType = NdisRequestSetInformation;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == OTHER_OID_STATUS);
    R.RequestType = NdisRequestQueryInformation;
    CHECK(MrvlMiniportOidRequest(&Adapter, &R) == OTHER_OID_STATUS);
    CHECK(OtherOidCalls == 3);
}

static void *ServiceThread(void *Context)
{
    (void)Context;
    IsServiceThread = 1;
    MrvlIoProcessEvents(&Adapter);
    return NULL;
}

static NDIS_STATUS RaceResetStatus;
static RESET_BUFFER RaceBuffer;
static NDIS_OID_REQUEST RaceRequest;

static void *ResetThread(void *Context)
{
    (void)Context;
    IsResetThread = 1;
    RaceResetStatus = ResetMethod(&RaceBuffer, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(RaceBuffer.Request),
                                  sizeof(RaceBuffer), &RaceRequest);
    Signal(&ResetDone);
    return NULL;
}

/* A firmware disconnect the station has taken but not indicated yet is indicated, with the AP's reason, before the
 * reset completes: by the reset itself when the event is still pending, and by the service thread, which the reset
 * waits for, when that thread already claimed it. A disassociation after the reset would end nwifi's next connect. */
static void TestResetAfterEvent(void)
{
    RESET_BUFFER B;
    NDIS_OID_REQUEST R;
    UCHAR Packet[16];
    pthread_t Service, Resetter;

    Reset(TRUE);
    MrvlIoHandleEvent(&Adapter, Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    CHECK(ResetMethod(&B, dot11_reset_type_phy_and_mac, Station, FALSE, sizeof(B.Request), sizeof(B), &R) == NDIS_STATUS_SUCCESS);
    CHECK(Disassociations == 1);
    CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007));
    CHECK(LinkDowns == 1);
    CHECK(Commands == 0);
    CHECK(Adapter.EventFlags == 0);
    MrvlIoProcessEvents(&Adapter);
    CHECK(Disassociations == 1);

    Reset(TRUE);
    InIndication = IndicationGo = ResetBlocked = ResetDone = 0;
    MrvlIoHandleEvent(&Adapter, Packet, MakeEventReason(Packet, MRVL_EVENT_DEAUTHENTICATED, 0x0007));
    pthread_create(&Service, NULL, ServiceThread, NULL);
    WaitFor(&InIndication);
    pthread_create(&Resetter, NULL, ResetThread, NULL);
    WaitEither(&ResetBlocked, &ResetDone);
    CHECK(Read(&ResetDone) == 0);
    Signal(&IndicationGo);
    pthread_join(Service, NULL);
    pthread_join(Resetter, NULL);
    CHECK(RaceResetStatus == NDIS_STATUS_SUCCESS);
    CHECK(RaceBuffer.Confirm.uStatusType == DOT11_STATUS_RESET_CONFIRM);
    CHECK(Disassociations == 1);
    CHECK(DisassociatedAfterReset == 0);
    CHECK(LastReason == (DOT11_ASSOC_STATUS_PEER_DEAUTHENTICATED | 0x0007));
    CHECK(LinkDowns == 1);
    CHECK(Commands == 0);
}

int main(void)
{
    TestEvents();
    TestDisconnect();
    TestConnect();
    TestKeys();
    TestReset();
    TestResetAfterEvent();
    printf("mrvlwifi conn: %d checks, %d failures\n", Checks, Failures);
    return Failures != 0;
}
