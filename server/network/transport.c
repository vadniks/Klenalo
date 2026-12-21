// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../../common/collections/treemap.h"
#include "../../common/collections/deque.h"
#include "../../common/collections/vector.h"
#include "transport.h"

// QUIC inspired application-level message-oriented transport protocol

// TODO: rename payload to body

// typedef enum : unsigned {
//     XPACKET_FLAG_ACKNOWLEDGEMENT = 1
// } XPacketFlags;

typedef struct xpacked {
    ushort size; // size of payload; size == 0 [and payload == null] means it's and acknowledgement packet (of the fact another packet denoted by sequence number has been successfully received)
    byte payload[];
} XPacketPayload;

typedef struct xpacked {
    ushort magic;
    unsigned sequence;
    unsigned acknowledgement; // next expected sequence
    unsigned flags;
    XPacketPayload;
} XPacket;

typedef struct {
    unsigned sequence;
    unsigned acknowledgement;
    ulong sentAt;
    unsigned retries;
    XPacketPayload;
} XPacketToRetransmit;

enum {
    XPACKET_PAYLOAD_MAX_SIZE = MAX_UDP_PAYLOAD_SIZE - sizeof(XPacket),
    RETRANSMISSION_TIMEOUT_MILLIS = 200,
    LAST_ACTIVITY_TIMEOUT = 50,
    MAX_RETRIES = 3,
    MAX_RETRANSMISSION_BUFFER_SIZE = 128
};

typedef struct {
    Endpoint endpoint;
    unsigned nextSequenceToSend;
    unsigned nextSequenceExpected;
    ulong lastActivityMillis;
    unsigned pendingAcknowledges;
    typed(Vector* restrict, XPacketToRetransmit* restrict) packetsToRetransmitVector;
    typed(Vector* restrict, XPacket* restrict) outOfOrderPacketsVector;
    typed(Deque* restrict, XPacketPayload* restrict) readyPayloadsQueue;
} Peer;

static constexpr Endpoint EMPTY_ENDPOINT = {};

static bool gInitialized = false;
static unsigned gInterfaceIndex = 0;
static typed(Treemap* restrict, Endpoint, Peer* restrict) gPeersMap = nullptr;

static void freePeersMap(void* restrict const _peer) {
    Peer* restrict const peer = _peer; // TODO: restrict here violates the contract, check such stuff in the entire project
    vectorDestroy(peer->packetsToRetransmitVector);
    vectorDestroy(peer->outOfOrderPacketsVector);
    dequeDestroy(peer->readyPayloadsQueue);
    free(peer);
}

void transportInit(const unsigned interfaceIndex) {
    assert(!gInitialized);
    gInitialized = true;

    gInterfaceIndex = interfaceIndex;
    gPeersMap = treemapCreate(freePeersMap);
}

// TODO: add connection establishment (like in tcp) so to inform a destination
// TODO: or drop keepalive mechanics and having moved it above use discovery pings as keepalive packets

static void sendPacket(const int socket, const Endpoint* restrict const endpoint, const XPacket* restrict const packet) {
    const unsigned packetSize = sizeof(XPacket) + packet->size;
    const long bytesSent = sendto(
        socket,
        packet,
        packetSize,
        MSG_DONTROUTE,
        (Sockaddr* restrict) &(SockaddrIn6) {
            AF_INET6,
            bswap((ushort) endpoint->port),
            0,
            endpoint->address,
            gInterfaceIndex
        },
        sizeof(SockaddrIn6)
    ); // may return ECONNREFUSED
    assert(bytesSent > 0); // or EAGAIN
    assert(bytesSent == packetSize);
}

// TODO: delete long enough unacknowledged packets from the buffer and then remove that unresponding peer from the map

unsigned transportUpdateInternals(const int socket) {
    assert(gInitialized);

    unsigned retransmissionsDone = 0;

    TreemapIterator* restrict iterator;
    treemapIterateBegin(gPeersMap, iterator);
    const Peer* restrict peer = nullptr;

    while ((peer = treemapIterate(iterator))) {
        XPacketToRetransmit* restrict packetToRetransmit = nullptr;
        const int packetsCount = vectorSize(peer->packetsToRetransmitVector);
        int packetIndex = 0;

        while (packetIndex < packetsCount && ((packetToRetransmit = vectorGet(peer->packetsToRetransmitVector, packetIndex++)))) {
            const ulong timestamp = currentTimeMillis();
            if (timestamp - packetToRetransmit->sentAt < RETRANSMISSION_TIMEOUT_MILLIS) continue;

            XPacket* restrict const packet = xalloca2(sizeof(XPacket) + packetToRetransmit->size);
            packet->magic = PACKET_MAGIC_XPACKET;
            packet->sequence = packetToRetransmit->sequence;
            packet->acknowledgement = packetToRetransmit->acknowledgement; // TODO: mark as retransmitted packets for the receiver to properly process them
            packet->flags = 0;
            packet->size = packetToRetransmit->size;
            memcpy(packet->payload, packetToRetransmit->payload, packetToRetransmit->size);
            sendPacket(socket, &peer->endpoint, packet);

            packetToRetransmit->sentAt = timestamp;
            packetToRetransmit->retries++;
            retransmissionsDone++; // TODO: check against possible sendto() returned errors

            if (packetToRetransmit->retries > MAX_RETRIES) { // TODO: what if an acknowledgement comes after retries maximum has been reached? - ignore it
                vectorRemove(peer->packetsToRetransmitVector, packetIndex);
                // TODO: this peer no longer responds - remove it
            }
        }
    }

    treemapIterateEnd(iterator);
    return retransmissionsDone;
}

// TODO: acknowledges are never get sent anywhere!!!

int transportCreateSocket(const In6Addr listenedAddress, const int listenedPort) {
    assert(gInitialized);

    int sock = 0;
    assert((sock = socket(AF_INET6, SOCK_DGRAM | SOCK_NONBLOCK, IPPROTO_UDP)) >= 0);
    assert(!setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, anonVar(1), sizeof(int)));
    assert(!setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, anonVar(1), sizeof(int)));

    const SockaddrIn6 addr = {
        AF_INET6,
        bswap((ushort) listenedPort),
        0,
        listenedAddress,
        gInterfaceIndex
    };
    assert(!bind(sock, (const Sockaddr* restrict) &addr, sizeof addr));

    return sock;
}

static Peer* findOrAddPeer(const Endpoint* restrict const endpoint) {
    const ulong hash = hashValue(endpoint, sizeof(Endpoint));
    Peer* restrict peer = treemapSearchKey(gPeersMap, hash);

    if (!peer) {
        peer = malloc(sizeof *peer);
        peer->endpoint = *endpoint;
        peer->nextSequenceToSend = 0;
        peer->nextSequenceExpected = 0;
        peer->lastActivityMillis = 0;
        peer->pendingAcknowledges = 0;
        peer->packetsToRetransmitVector = vectorCreate(free);
        peer->outOfOrderPacketsVector = vectorCreate(free);
        peer->readyPayloadsQueue = dequeCreate(free);
        treemapInsert(gPeersMap, hash, peer);
    } else
        assert(equals(endpoint, &peer->endpoint, sizeof(Endpoint)));

    return peer;
}

void transportDiscoveryBroadcastReceived(const Endpoint* restrict const endpoint) {
    assert(gInitialized);
    Peer* restrict const peer = findOrAddPeer(endpoint);
    peer->lastActivityMillis = currentTimeMillis();
}

#undef transportSend
ushort transportSend(const int socket, const void* restrict const buffer, const ushort size, const Endpoint* restrict const endpoints) {
    assert(gInitialized);

    assert(size <= XPACKET_PAYLOAD_MAX_SIZE);
    ushort sent = 0;

    Endpoint endpoint;
    unsigned i = 0;
    do {
        endpoint = endpoints[i++];

        Peer* restrict const peer = findOrAddPeer(&endpoint);
        if (vectorSize(peer->packetsToRetransmitVector) >= MAX_RETRANSMISSION_BUFFER_SIZE) continue; // TODO: a packet would be just dropped completely - not good, just display an error to user for them to retry later?

        XPacket* restrict const packet = xalloca2(sizeof(XPacket) + size);
        packet->magic = PACKET_MAGIC_XPACKET;
        packet->sequence = peer->nextSequenceToSend;
        packet->acknowledgement = peer->nextSequenceExpected;
        packet->flags = 0;
        packet->size = size;
        memcpy(packet->payload, buffer, size);
        const ulong sentAt = currentTimeMillis();
        sendPacket(socket, &endpoint, packet);

        XPacketToRetransmit* restrict const packetToRetransmit = malloc(sizeof(XPacketToRetransmit) + size);
        packetToRetransmit->sequence = packet->sequence;
        packetToRetransmit->acknowledgement = packet->acknowledgement;
        packetToRetransmit->size = packet->size;
        packetToRetransmit->sentAt = sentAt;
        packetToRetransmit->retries = 0;
        memcpy(packetToRetransmit->payload, buffer, size);
        vectorAddBack(peer->packetsToRetransmitVector, packetToRetransmit);

        peer->nextSequenceToSend++;
        peer->lastActivityMillis = sentAt;
        peer->pendingAcknowledges++;
        sent++;
    } while (!equals(&endpoint, &EMPTY_ENDPOINT, sizeof(Endpoint)));

    return sent;
}

static unsigned receivePacket(const int socket, Endpoint* restrict const endpoint, XPacket* restrict const packet, const ushort payloadSize) {
    SockaddrIn6 addr;
    unsigned socklen = sizeof(SockaddrIn6);

    const unsigned packetSize = sizeof(XPacket) + payloadSize;
    const auto bytesRead = (int) recvfrom(socket, packet, packetSize, 0, (Sockaddr* restrict) &addr, &socklen);
    assert(socklen == sizeof(SockaddrIn6));

    endpoint->address = addr.sin6_addr;
    endpoint->port = addr.sin6_port;

    if (bytesRead < 0 && errno == EWOULDBLOCK) return 0; // no more packets to read
    // TODO: check for whether it's xpacket or discoveryPing or else (ignore) on the caller's side
    // if (bytesRead > 0 && bytesRead < (int) sizeof(XPacket)) return 0; // unknown/unexpected packet - network noise

    return bytesRead;
}

// TODO: unite both discovery and transport modules

ushort transportReceive(const int socket, void* restrict const buffer, const ushort size, Endpoint* restrict const endpoint) {
    assert(gInitialized);

    constexpr unsigned packetSize = sizeof(XPacket) + XPACKET_PAYLOAD_MAX_SIZE;
    XPacket* restrict const packet = xalloca2(packetSize);
    memset(packet, 0, packetSize);

    const unsigned bytesRead = receivePacket(socket, endpoint, packet, XPACKET_PAYLOAD_MAX_SIZE);
    if (!bytesRead || packet->magic != PACKET_MAGIC_XPACKET || packet->magic != PACKET_MAGIC_DISCOVERY_BROADCAST) return 0;

    Peer* restrict const peer = findOrAddPeer(endpoint);
    peer->lastActivityMillis = currentTimeMillis();

    if (packet->magic == PACKET_MAGIC_DISCOVERY_BROADCAST) return 0; // TODO: fetch one more packet or fetch until discovery broadcasts end
    // TODO: while ((packet = receive()) && packet.magic == discoveryBroadcast) <update peers' lastActivity>; packet = receive; if (null) return; if (xpacket) <hand it out>

    if (!packet->size) { // if packet is acknowledgement
        // assert(peer->pendingAcknowledges); if decrementing
        peer->pendingAcknowledges++;

        for (int i = 0; i < vectorSize(peer->packetsToRetransmitVector); i++) {
            XPacketToRetransmit* restrict const packetToRetransmit = vectorGet(peer->packetsToRetransmitVector, i);
            if (packetToRetransmit->sequence == packet->acknowledgement)
                vectorRemove(peer->packetsToRetransmitVector, i);
        }
    } else {
        XPacket* restrict const ack = xalloca2(sizeof *ack);
        ack->magic = PACKET_MAGIC_XPACKET;
        ack->sequence = 0;
        ack->acknowledgement = packet->sequence;
        ack->flags = 0;
        ack->size = 0;
        sendPacket(socket, endpoint, ack);

        if (peer->pendingAcknowledges) peer->pendingAcknowledges--;
    }

    // <process discovery pings>

    if (packet->sequence == peer->nextSequenceExpected) {
        XPacketPayload* restrict payload = malloc(sizeof *payload + packet->size);
        payload->size = packet->size;
        memcpy(payload->payload, packet->payload, packet->size);
        dequeQueuePush(peer->readyPayloadsQueue, payload);

        peer->nextSequenceExpected++;

        while (vectorSize(peer->outOfOrderPacketsVector) > 0 && ((XPacket* restrict) vectorGet(peer->outOfOrderPacketsVector, 0))->sequence == peer->nextSequenceExpected) {
            payload = malloc(sizeof *payload + packet->size);
            payload->size = packet->size;
            memcpy(payload->payload, packet->payload, packet->size);
            dequeQueuePush(peer->readyPayloadsQueue, payload);

            peer->nextSequenceExpected++;

            vectorRemove(peer->outOfOrderPacketsVector, 0);
        }
    } else if (packet->sequence > peer->nextSequenceExpected) {
        XPacket* restrict const copy = malloc(sizeof *copy);
        memcpy(copy, packet, sizeof *packet + packet->size);
        vectorAddBack(peer->outOfOrderPacketsVector, copy);
    }

    ushort bytesCopied = 0;
    XPacketPayload* restrict const payload = dequeQueuePop(peer->readyPayloadsQueue, false);
    if (payload) memcpy(buffer, payload->payload, bytesCopied = min(size, payload->size));

    return bytesCopied;
}

// TODO: also track for duplicated packets and ignore them
// TODO: also check for damaged packets via udp's builtin checksum and ignore them - kernel does this for us

void transportQuit() {
    assert(gInitialized);
    gInitialized = false;

    treemapDestroy(gPeersMap);
}

// TODO: setsockopt IPV6_MULTICAST_LOOP for discovery module
// TODO: setsockopt IPV6_V6ONLY for every socket
// TODO: check for IP(V6)_MTU at the startup
// TODO: check for errors with IP(V6)_RECVERR MSG_ERRQUEUE recvmsg()
// TODO: ipsec? IP_PASSSEC SCM_SECURITY SO_PEERSEC recvmsg()
