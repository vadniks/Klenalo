// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../../common/collections/treemap.h"
#include "../../common/collections/deque.h"
#include "../../common/collections/vector.h"
#include "transport.h"

// QUIC, MTP inspired application-level message-oriented point-to-multipoint-like mesh-network transport protocol

typedef struct xpacked {
    ushort size;
    byte body[];
} XPacketBody;

typedef enum : unsigned {
    XPACKET_FLAG_NACK = 0b01,
    XPACKET_FLAG_RETRANSMITTED = 0b10
} XPacketFlag;

typedef struct xpacked {
    ushort magic;
    XPacketFlag flags;
    unsigned sequence;
    XPacketBody;
} XPacket;

typedef struct {
    unsigned sequence;
    ulong sentAt;
    XPacketBody;
} Retransmittee;

typedef struct {
    unsigned sequence;
    ulong discoveredAt;
    unsigned retries;
} MissingSequence;

typedef struct {
    Endpoint endpoint;
    unsigned sendSequence; // sequence of the last packet that we have sent so far; next_send_seq
    unsigned receiveSequence; // sequence of the last successfully in-order delivered packet we have received; expected_recv_seq
    ulong lastActivity;
    byte totalMissedPackets;
    typed(Treemap* restrict, unsigned, Retransmittee* restrict) retransmissionBuffer; // save every sent packet here for later retransmission
    typed(Vector* restrict, XPacket* restrict) outOfOrderBuffer; // receive buffer holds possibly out of order packets until reordering
    typed(Deque* restrict, XPacketBody* restrict) readyQueue; // actual data, ordered and ready to be handed out to the outside
    typed(Treemap* restrict, unsigned, MissingSequence* restrict) missingSequences; // sequences of packets we haven't received and which have created gaps, try to recover them via nacks
} Peer;

static constexpr Endpoint EMPTY_ENDPOINT = {};

static bool gInitialized = false;
static unsigned gInterfaceIndex = 0;
static typed(Treemap* restrict, Endpoint, Peer* restrict) gPeers = nullptr;
static TreemapIterator* gPeersIterator = nullptr; // TODO: reset it everytime gPeers is modified? or not needed?

static Peer* peerCreate(const Endpoint* restrict const endpoint) {
    Peer* restrict const peer = malloc(sizeof *peer);
    peer->endpoint = *endpoint;
    peer->sendSequence = 0;
    peer->receiveSequence = 0;
    peer->lastActivity = 0;
    peer->totalMissedPackets = 0;
    peer->retransmissionBuffer = treemapCreate(free);
    peer->outOfOrderBuffer = vectorCreate(free);
    peer->readyQueue = dequeCreate(free);
    peer->missingSequences = treemapCreate(free);
    return peer;
}

static void peerDestroy(void* restrict const object) {
    Peer* restrict const peer = object;
    treemapDestroy(peer->retransmissionBuffer);
    vectorDestroy(peer->outOfOrderBuffer);
    dequeDestroy(peer->readyQueue);
    treemapDestroy(peer->missingSequences);
    free(peer);
}

void transportInit(const unsigned interfaceIndex) {
    assert(!gInitialized);
    gInitialized = true;

    gInterfaceIndex = interfaceIndex;
    gPeers = treemapCreate(peerDestroy);
    treemapIterateBegin(gPeers, gPeersIterator);
}

int transportTick(const int socket) {
    return 0;
}

int transportCreateSocket(const In6Addr listenedAddress, const ushort listenedPort) {
    return 0;
}

void transportDiscoveryBroadcastReceived(const Endpoint* restrict const endpoint) {

}

#undef transportSend
short transportSend(const int socket, const void* restrict const buffer, const ushort buffSize, const Endpoint* restrict const endpoints) {
    return 0;
}

bool transportHasPendingReceivedPackets(const int socket) {
    return false;
}

short transportReceive(const int socket, void* restrict const buffer, const ushort buffSize, Endpoint* restrict const endpoint) {
    return 0;
}

testfun void $transportSimulatePacketsLoss() {

}

testfun void $transportSimulatePacketsDelayed() {

}

void transportQuit() {
    assert(gInitialized);
    gInitialized = false;

    treemapIterateEnd(gPeersIterator);
    treemapDestroy(gPeers);
}
