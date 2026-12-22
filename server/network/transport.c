// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../../common/collections/treemap.h"
#include "../../common/collections/deque.h"
#include "../../common/collections/vector.h"
#include "transport.h"

// QUIC, MTP inspired application-level message-oriented point-to-multipoint-like transport protocol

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
    unsigned sequence;
    XPacketFlag flags;
    XPacketBody;
} XPacket;

typedef struct {
    unsigned sequence;
    ulong sentAt;
    XPacketBody;
} Retransmittee;

enum {
    XPACKET_BODY_MAX_SIZE = MAX_UDP_PAYLOAD_SIZE - sizeof(XPacket)
};

typedef struct {
    Endpoint endpoint;
    unsigned sendSequence, receiveSequence;
    ulong lastActivity;
    typed(Vector* restrict, Retransmittee* restrict) retransmissionBuffer;
    typed(Vector* restrict, XPacket* restrict) outOfOrderBuffer;
    typed(Deque* restrict, XPacketBody* restrict) readyQueue;
} Peer;

static constexpr Endpoint EMPTY_ENDPOINT = {};

static bool gInitialized = false;
static unsigned gInterfaceIndex = 0;
static typed(Treemap* restrict, Endpoint, Peer* restrict) gPeers = nullptr;

static void freePeer(void* restrict const object) {
    Peer* const peer = object;
    vectorDestroy(peer->retransmissionBuffer);
    vectorDestroy(peer->outOfOrderBuffer);
    dequeDestroy(peer->readyQueue);
    free(peer);
}

void transportInit(const unsigned interfaceIndex) {
    assert(!gInitialized);
    gInitialized = true;

    gInterfaceIndex = interfaceIndex;
    gPeers = treemapCreate(freePeer);
}

static void sendPacket(const int socket, const Endpoint* restrict const endpoint, const XPacket* restrict const packet) {
    const unsigned packetSize = sizeof(XPacket) + packet->size;
    const long bytesSent = sendto(
        socket,
        packet,
        packetSize,
        MSG_NOSIGNAL | MSG_DONTROUTE,
        (Sockaddr* restrict) &(SockaddrIn6) {
            AF_INET6,
            bswap((ushort) endpoint->port),
            0,
            endpoint->address,
            gInterfaceIndex
        },
        sizeof(SockaddrIn6)
    );

    if (bytesSent < 0) {
        if (errno == EWOULDBLOCK) assert(false); // ignore, should not happen, abort for now // TODO: temp
        else if (errno == ECONNRESET) assert(false); // destination is down, abort for now // TODO: temp
        else if (errno == ENETDOWN || errno == ENETUNREACH) assert(false); // network is down - not our problems, shouldn't be ever - fatal error
        else if (errno == EMSGSIZE) assert(false); // we have messed up - fatal error
        else if (errno == EINTR) assert(false); // signal has just arisen, ignore, as it most likely was sigint/sigterm (others are ignored or unsupported), abort for now // TODO: temp
        else assert(false); // unknown shit
    }

    // assert(bytesSent > 0); // or EAGAIN
    assert(bytesSent == packetSize); // TODO: temp
}

static void reorderBufferedPackets(Peer* restrict const peer) {
    // same as inside receive?
}

unsigned transportUpdateInternals(const int socket) {
    assert(gInitialized);

    TreemapIterator* restrict iterator;
    treemapIterateBegin(gPeers, iterator);
    Peer* restrict peer;
    while ((peer = treemapIterate(iterator)))
        reorderBufferedPackets(peer);
    treemapIterateEnd(iterator);

    return 0;
}

int transportCreateSocket(const In6Addr listenedAddress, const int listenedPort) {
    assert(gInitialized);

    int sock = 0;
    assert((sock = socket(AF_INET6, SOCK_DGRAM | SOCK_NONBLOCK, IPPROTO_UDP)) >= 0);
    assert(!setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, anonVar(1), sizeof(int)));
    assert(!setsockopt(sock, IPPROTO_IPV6, IPV6_V6ONLY, anonVar(1), sizeof(int)));
    assert(!setsockopt(sock, IPPROTO_IPV6, IPV6_DONTFRAG, anonVar(1), sizeof(int)));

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
    Peer* restrict peer = treemapSearchKey(gPeers, hash);

    if (!peer) {
        peer = malloc(sizeof *peer);
        peer->endpoint = *endpoint;
        peer->sendSequence = 0;
        peer->receiveSequence = 0;
        peer->lastActivity = 0;
        peer->retransmissionBuffer = vectorCreate(free);
        peer->outOfOrderBuffer = vectorCreate(free);
        peer->readyQueue = dequeCreate(free);
        treemapInsert(gPeers, hash, peer);
    }

    return peer;
}

void transportDiscoveryBroadcastReceived(const Endpoint* restrict const endpoint) {
    assert(gInitialized);
    Peer* restrict const peer = findOrAddPeer(endpoint);
    peer->lastActivity = currentTimeMillis();
}

static int sendToNode(const int socket, const void* restrict const buffer, const ushort size, const Endpoint* restrict const endpoint) {
    Peer* restrict const peer = findOrAddPeer(endpoint);

    XPacket* restrict const packet = xalloca2(sizeof *packet + size);
    packet->magic = PACKET_MAGIC_XPACKET;
    packet->sequence = peer->sendSequence;
    packet->flags = 0;
    packet->size = size;
    memcpy(packet->body, buffer, size);
    sendPacket(socket, endpoint, packet);

    peer->sendSequence++;
    peer->lastActivity = currentTimeMillis();

    Retransmittee* restrict const retransmittee = malloc(sizeof *retransmittee + size);
    retransmittee->sequence = packet->sequence;
    retransmittee->sentAt = peer->lastActivity;
    retransmittee->size = size;
    memcpy(retransmittee->body, buffer, size);
    vectorAddBack(peer->retransmissionBuffer, retransmittee);

    return sizeof *packet + size; // TODO: temp
}

#undef transportSend
unsigned transportSend(const int socket, const void* restrict const buffer, const ushort size, const Endpoint* restrict endpoints) {
    assert(gInitialized && size <= XPACKET_BODY_MAX_SIZE);

    unsigned sent = 0;
    do sent += sendToNode(socket, buffer, size, endpoints) == sizeof(XPacket) + size ? 1 : 0;
    while (!equals(endpoints++, &EMPTY_ENDPOINT, sizeof(Endpoint)));

    return sent;
}

bool transportHasPendingReceivedPackets(const int socket) {
    assert(gInitialized);

    int bytesReady = 0;
    assert(!ioctl(socket, SIOCINQ, &bytesReady));

    return bytesReady >= (int) sizeof(XPacket); // size of the next pending datagram if any (zero-sized datagrams ignored)
}

// TODO: ignore zero-sized datagrams in receive and query next or until expected
// TODO: check if kernel's receive buffer has at least sizeof(XPacket) bytes to ensure reading full packet and not partially - transmit atomically

static ushort receivePacket(const int socket, Endpoint* restrict const endpoint, XPacket* restrict const packet, const ushort bodySize) {
    SockaddrIn6 addr;
    unsigned socklen = sizeof(SockaddrIn6);

    const auto bytesRead = (int) recvfrom(socket, packet, sizeof(XPacket) + bodySize, 0, (Sockaddr* restrict) &addr, &socklen);
    assert(socklen == sizeof(SockaddrIn6));

    endpoint->address = addr.sin6_addr;
    endpoint->port = addr.sin6_port;

    if (bytesRead < 0) {
        if (errno == EWOULDBLOCK) return 0; // no packet to read yet
        else if (errno == ECONNREFUSED) assert(false); // shouldn't happen as it's not connection-oriented, fatal error
        else if (errno == ENETDOWN || errno == ENETUNREACH) assert(false); // network is down - not our problems, shouldn't be ever - fatal error
        else if (errno == EINTR) assert(false); // signal has just arisen, ignore, as it most likely was sigint/sigterm (others are ignored or unsupported), abort for now // TODO: temp
        else assert(false); // unknown shit
    }

    if (bytesRead < (int) sizeof(XPacket)) assert(false); // not our packet, abort for now // TODO: temp
    if (packet->magic != PACKET_MAGIC_XPACKET && packet->magic != PACKET_MAGIC_DISCOVERY_BROADCAST) assert(false); // same

    return (ushort) bytesRead;
}

static void processNack(const int socket, const Peer* restrict const peer, const XPacket* restrict const packet) {
    assert(packet->size % sizeof(unsigned) == 0); // TODO: or schedule for deferred retransmission inside updateInternals() to process nacks asynchronously

    for (ushort i = 0; i < packet->size; i += sizeof(unsigned)) {
        const unsigned missingSequence = *(unsigned*) (packet->body + i);

        for (int j = 0; j < vectorSize(peer->retransmissionBuffer); j++) {
            const Retransmittee* restrict const retransmittee = vectorGet(peer->retransmissionBuffer, j);
            if (retransmittee->sequence != missingSequence) continue; // TODO: replace vector with treemap

            XPacket* restrict const packet2 = xalloca2(sizeof(XPacket) + retransmittee->size);
            packet2->magic = PACKET_MAGIC_XPACKET;
            packet2->sequence = retransmittee->sequence;
            packet2->flags = XPACKET_FLAG_RETRANSMITTED;
            packet2->size = retransmittee->size;
            memcpy(packet2->body, retransmittee->body, packet2->size);
            sendPacket(socket, &peer->endpoint, packet2);
        }
    }
}

static Compared xpacketComparator(const void* restrict const a, const void* restrict const b) {
    const XPacket* const aa = a, * const bb = b;
    return aa->sequence < bb->sequence
        ? COMPARED_LESS
        : aa->sequence > bb->sequence
            ? COMPARED_GREATER
            : COMPARED_EQUAL;
}

static void enqueueReadyPacketBody(Peer* restrict const peer, const XPacket* restrict const packet) {
    XPacketBody* restrict const body = malloc(sizeof *body + packet->size);
    body->size = packet->size;
    memcpy(body->body, packet->body, body->size);

    dequeQueuePush(peer->readyQueue, body);
    peer->receiveSequence++; // TODO: what to do on overflow? ...which is hardly possible to ever happen though due to huge numeric maximum
}

static void processDataPacket(Peer* restrict const peer, const XPacket* restrict const packet) {
    assert(packet->size);

    if (packet->sequence == peer->receiveSequence) { // in order, expected
        enqueueReadyPacketBody(peer, packet);

        while (true) {
            if (!vectorSize(peer->outOfOrderBuffer)) break;

            XPacket* restrict const reordered = vectorGet(peer->outOfOrderBuffer, 0);
            if (reordered->sequence != peer->receiveSequence) break;

            enqueueReadyPacketBody(peer, reordered);
            vectorRemove(peer->outOfOrderBuffer, 0); // TODO: replace with queue
        }
    } else if (packet->sequence > peer->receiveSequence) { // out of order, expected ones are missed
        const ushort copySize = sizeof(XPacket) + packet->size;
        XPacket* restrict const copy = malloc(copySize);
        memcpy(copy, packet, copySize);

        vectorAddBack(peer->outOfOrderBuffer, copy);
        // vectorQSort(peer->outOfOrderBuffer, xpacketComparator);
    } else ; // retransmitted, ignore here
}

ushort transportReceive(const int socket, void* restrict const buffer, const ushort size, Endpoint* restrict const endpoint) {
    assert(gInitialized && size <= XPACKET_BODY_MAX_SIZE);

    constexpr ushort packetSize = sizeof(XPacket) + XPACKET_BODY_MAX_SIZE;
    XPacket* restrict const packet = xalloca2(packetSize);
    memset(packet, 0, packetSize);
    const ushort bytesRead = receivePacket(socket, endpoint, packet, XPACKET_BODY_MAX_SIZE);

    Peer* restrict const peer = findOrAddPeer(endpoint);

    // if (!bytesRead) {} // nothing has been read, skip or return 0
    if (bytesRead) {
        if (packet->magic == PACKET_MAGIC_DISCOVERY_BROADCAST) // TODO: these sockets are not joined into multicast group so they wouldn't ever receive broadcasts/multicasts - remove
            peer->lastActivity = currentTimeMillis();
        else if (checkSetFlag(packet->flags, XPACKET_FLAG_NACK))
            processNack(socket, peer, packet); // TODO: try to receive a packet until it's actual data packet and loop while packets are nacks or else nonzero (ignore)
        else
            processDataPacket(peer, packet);
    } else ; // nothing has been received, try buffered packets

    ushort bodyBytesRead = 0;

    XPacketBody* restrict const readyBody = dequeQueuePop(peer->readyQueue, false);
    if (readyBody) {
        memcpy(buffer, readyBody->body, bodyBytesRead = min(size, readyBody->size));
        free(readyBody);
    } else {
        assert(bytesRead || !bytesRead && !packet->size);
        memcpy(buffer, packet->body, bodyBytesRead = min(size, packet->size)); // implicitly if bytesRead > 0 as packet-size would be zero otherwise
    }

    return bodyBytesRead;
}

void transportQuit() {
    assert(gInitialized);
    gInitialized = false;

    treemapDestroy(gPeers);
}
