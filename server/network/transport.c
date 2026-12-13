// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "transport.h"

// QUIC inspired application-level message-oriented transport protocol

typedef enum : byte {
    XPACKET_TYPE_DATA,
    XPACKET_TYPE_ACKNOWLEDGE,
    XPACKET_TYPE_PULSE,
    XPACKET_TYPE_CLOSE,
    XPACKET_TYPE_ERROR
} XPacketType;

typedef struct xpacked {
    ushort magic;
    XPacketType type;
    unsigned flags;
    ulong packetNumber; // global monotonic counter incrementing on every packet tried to be sent
    unsigned messageSequence; // monotonic incrementing counter per socket
    ushort bodySize;
    ulong checksum;
    byte body[];
} XPacket; // our/application packet, so it's distinguishable from ordinary udp packet
staticAssert(sizeof(XPacket) <= MAX_UDP_PAYLOAD_SIZE);

static constexpr ushort XPACKET_MAGIC = 0x534d;
static constexpr unsigned XPACKET_BODY_MAX_SIZE = MAX_UDP_PAYLOAD_SIZE - sizeof(XPacket);
static constexpr unsigned PEER_SEND_RECEIVE_WINDOW_SIZE = 64;

typedef enum {
    PEER_STATE_ACTIVE,
    PEER_STATE_SUSPECT, // suspected to be closed/interrupted
    PEER_STATE_CLOSED
} PeerState;

typedef struct {
    ulong packetNumber;
    unsigned messageSequence;
    unsigned retryCount;
    ushort bodySize;
    byte body[];
} UnacknowledgedSentPacket;

typedef struct {
    unsigned messageSequence;
    ushort bodySize;
    byte body[];
} OutOfOrderReceivedPacket;

typedef struct {
    Endpoint endpoint;
    PeerState state;
    ulong lastHeardMillis;
    ulong lastSentMillis;
    UnacknowledgedSentPacket sendWindow[PEER_SEND_RECEIVE_WINDOW_SIZE];
    uint retransmissionTimeout;
    OutOfOrderReceivedPacket receiveWindow[PEER_SEND_RECEIVE_WINDOW_SIZE];
    bool acknowledgementPending;
} Peer;

void transportInit() {

}

#undef transportSend
ulong transportSend(const int socket, void* restrict const buffer, const ulong size, const Endpoint* restrict const* restrict const endpoints) {
    return 0;
}

ulong transportReceive(const int socket, void* restrict const buffer, const ulong size, Endpoint* restrict const endpoint) {
    return 0;
}

void transportQuit() {

}
