// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

//
// DEPRECATED OLD VERSION TO BE REMOVED
//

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
    unsigned sequence;
    XPacketFlag flags;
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

enum {
    XPACKET_BODY_MAX_SIZE = MAX_UDP_PAYLOAD_SIZE - sizeof(XPacket), // so the kernel's networking impl could send a packet inside a datagram atomically without fragmentation
    MISSING_PACKET_TIMEOUT = 1000,
    PEER_MAX_INACTIVE_TIMEOUT = 5000,
    MISSING_PACKET_MAX_RETRIES = 3,
    MAX_TOTAL_MISSED_PACKETS = 5
};

// TODO: for the future groups: multicast send a group message (encrypted) to everyone (or to members of a ipv6's multicast group) so each one could get it simultaneously - so here we're gonna need to implement multicast and not only just-everyone-in-a-subnet
// TODO: and also - so neighbours could retransmit a message missed by someone - not only the original sender - gossip mechanics (gossip based reliable broadcast) and epidemic dissemination

typedef struct {
    Endpoint endpoint;
    unsigned sendSequence, receiveSequence;
    ulong lastActivity;
    byte totalMissedPackets;
    typed(Vector* restrict, Retransmittee* restrict) retransmissionBuffer; // save every sent packet here for later retransmission // TODO: change to treemap
    typed(Vector* restrict, XPacket* restrict) outOfOrderBuffer; // receive buffer holds possibly out of order packets until reordering
    typed(Deque* restrict, XPacketBody* restrict) readyQueue; // actual data, ordered and ready to be handed out to the outside
    typed(Vector* restrict, MissingSequence* restrict) missingSequences; // sequences of packets we haven't received and which have created gaps, try to recover them via nacks // TODO: change to treemap
} Peer;

static constexpr Endpoint EMPTY_ENDPOINT = {};

static bool gInitialized = false;
static unsigned gInterfaceIndex = 0;
static typed(Treemap* restrict, Endpoint, Peer* restrict) gPeers = nullptr;

static void freePeer(void* restrict const object) {
    Peer* restrict const peer = object; // TODO: this actually violates the restrict contact but it works anyway so...
    vectorDestroy(peer->retransmissionBuffer);
    vectorDestroy(peer->outOfOrderBuffer);
    dequeDestroy(peer->readyQueue);
    vectorDestroy(peer->missingSequences);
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

static void enqueueReadyPacketBody(Peer* restrict const peer, const XPacket* restrict const packet) {
    XPacketBody* restrict const body = malloc(sizeof *body + packet->size);
    body->size = packet->size;
    memcpy(body->body, packet->body, body->size);

    dequeQueuePush(peer->readyQueue, body);
    peer->receiveSequence++; // TODO: what to do on overflow? ...which is hardly possible to ever happen though due to huge numeric maximum
}

static void reorderBufferedPackets(Peer* restrict const peer) { // TODO: move to receive()
    while (true) {
        if (!vectorSize(peer->outOfOrderBuffer)) break; // TODO: sort readyQueue via qsort()

        const XPacket* restrict const reordered = vectorGet(peer->outOfOrderBuffer, 0); // TODO: replace with queue
        if (reordered->sequence != peer->receiveSequence) break; // TODO: continue? - how would it stop then...

        enqueueReadyPacketBody(peer, reordered);
        vectorRemove(peer->outOfOrderBuffer, 0);
    }
    // TODO: qsort(readyQueue)
}

// TODO: finite retries count

static void requestMissingPackets(const int socket, const Peer* restrict const peer, typed(const Vector* restrict const, unsigned) sequencesToRequest) {
    const ushort count = (ushort) vectorSize(sequencesToRequest), bodySize = count * sizeof(unsigned);
    assert(bodySize <= XPACKET_BODY_MAX_SIZE);

    XPacket* restrict const packet = xalloca2(sizeof(XPacket) + bodySize);
    packet->magic = PACKET_MAGIC_XPACKET;
    packet->sequence = peer->sendSequence; // doesn't actually matter
    packet->flags = XPACKET_FLAG_NACK;
    packet->size = bodySize;
    memset(packet->body, 0, bodySize);

    for (int i = 0; i < count && i * sizeof(unsigned) < XPACKET_BODY_MAX_SIZE; i++)
        ((unsigned*) packet->body)[i] = (unsigned) (ulong) vectorGet(sequencesToRequest, i);

    sendPacket(socket, &peer->endpoint, packet);
}

// TODO: delete buffered packets for retransmission after a certain timeout - make them fade with time

static void checkOnMissingPackets(const int socket, Peer* restrict const peer, const ulong timestamp) {
    typed(Vector* restrict const, unsigned) sequencesToRequest = vectorCreate(nullptr);

    for (int i = 0; i < vectorSize(peer->missingSequences); i++) {
        // if a missing packet hasn't been received long enough - abandon it and report unrecoverable loss to the client - hardly ever possible to happen in a functional network - optimistic strategy
        MissingSequence* restrict const sequence = vectorGet(peer->missingSequences, i);
        if (timestamp - sequence->discoveredAt < MISSING_PACKET_TIMEOUT && sequence->retries < MISSING_PACKET_MAX_RETRIES) {
            if (i <= XPACKET_BODY_MAX_SIZE / (int) sizeof(unsigned))
                vectorAddBack(sequencesToRequest, (void*) (ulong) sequence->sequence); // TODO: optimize
            else ; // ignored - leave for the next tick/update

            sequence->retries++;
            continue;
        }

        vectorRemove(peer->missingSequences, i); // TODO: can actually cause problems us index gets updated here - might skip last or next item inside the vector, check these cases everywhere
        peer->totalMissedPackets++;
        peer->receiveSequence++; // so to advance the next expected sequence and move to the next packet which is hopefully delivered successfully otherwise just skip it
        // TODO: maybe advance the next expected sequence only if the packet's sequence is the current expected sequence?
        // TODO: properly update/adjust receiveSequence (the order) on abandoning missed packets

        printf("packet with sequence %u abandoned\n", sequence->sequence); // TODO: temp
        // TODO: inside receive it should wait until all missing packet (lost in different times) have been received or until they have been abandoned - in that case receive should skip it and present the rest (descendants)
    }

    requestMissingPackets(socket, peer, sequencesToRequest);
    vectorDestroy(sequencesToRequest);
}

int transportTick(const int socket) {
    assert(gInitialized);
    const ulong timestamp = currentTimeMillis();

    typed(Vector* restrict const, ulong) peersHashesToRemove = vectorCreate(nullptr);

    TreemapIterator* restrict iterator;
    treemapIterateBegin(gPeers, iterator);
    Peer* restrict peer;
    while ((peer = treemapIterate(iterator, nullptr))) {
        reorderBufferedPackets(peer);
        checkOnMissingPackets(socket, peer, timestamp);

        if (timestamp - peer->lastActivity >= PEER_MAX_INACTIVE_TIMEOUT || peer->totalMissedPackets >= MAX_TOTAL_MISSED_PACKETS)
            vectorAddBack(peersHashesToRemove, (void*) hashValue(&peer->endpoint, sizeof(Endpoint)));
    }
    treemapIterateEnd(iterator);

    for (int i = 0; i < vectorSize(peersHashesToRemove); i++)
        treemapRemove(gPeers, (ulong) vectorGet(peersHashesToRemove, i)); // TODO: notify the app peer has been removed and also remove it from discovery
    vectorDestroy(peersHashesToRemove);

    return 0; // TODO: return number of retransmissions made
}

int transportCreateSocket(const In6Addr listenedAddress, const ushort listenedPort) {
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
        peer->totalMissedPackets = 0;
        peer->retransmissionBuffer = vectorCreate(free);
        peer->outOfOrderBuffer = vectorCreate(free);
        peer->readyQueue = dequeCreate(free);
        peer->missingSequences = vectorCreate(free);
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
short transportSend(const int socket, const void* restrict const buffer, const ushort buffSize, const Endpoint* restrict endpoints) {
    assert(gInitialized && buffSize <= XPACKET_BODY_MAX_SIZE);

    short sent = 0;
    do sent += sendToNode(socket, buffer, buffSize, endpoints) == sizeof(XPacket) + buffSize ? 1 : 0;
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

// TODO: retries count should be in MissingSequence (missing packet entry) to limit the number of times that missing packet is requested and to accelerate its fading, its sentAt's timeout also should contribute to this
// TODO: whether to drop a peer should be considered from its lastActivity's timeout and number of abandoned packets sent to it

static void processNack(const int socket, const Peer* restrict const peer, const XPacket* restrict const packet) {
    assert(packet->size % sizeof(unsigned) == 0); // TODO: or schedule for deferred retransmission inside updateInternals() to process nacks asynchronously

    const auto retransmitteesCount = (ushort) vectorSize(peer->retransmissionBuffer); // TODO: screw non int/long types as only longword and quadword aare actually used in compiled assembly
    ushort missingPacketsFound = 0;

    for (ushort i = 0; i < packet->size; i += sizeof(unsigned)) {
        const unsigned missingSequence = *(unsigned*) (packet->body + i);

        for (int j = 0; j < retransmitteesCount; j++) { // TODO: retransmitted packets are never deleted, remove a packet from the retransmission buffer after either a timeout or after certain amount of consecutive packets has been retransmitted or after the receiveSequence has become bigger by N or when retransmitte's sentAt has timed out
            Retransmittee* restrict const retransmittee = vectorGet(peer->retransmissionBuffer, j);
            if (retransmittee->sequence != missingSequence) continue; // ignore absence - abandon // TODO: replace vector with treemap

            XPacket* restrict const packet2 = xalloca2(sizeof(XPacket) + retransmittee->size); // TODO: if a requested retransmitted packet is absent - nothing would happen here but a recipient/inquirer would never receive it and thus it needs to eventually mark the packet as lost and possibly mark this peer as not responding
            packet2->magic = PACKET_MAGIC_XPACKET;
            packet2->sequence = retransmittee->sequence;
            packet2->flags = XPACKET_FLAG_RETRANSMITTED;
            packet2->size = retransmittee->size;
            memcpy(packet2->body, retransmittee->body, packet2->size);

            retransmittee->sentAt = currentTimeMillis(); // TODO: update lastActivity and sentAt where relevant
            sendPacket(socket, &peer->endpoint, packet2);
            missingPacketsFound++;
        }
    }

    assert(missingPacketsFound == retransmitteesCount); // shouldn't happen, ignore but for now make it fail, report unrecoverable loss of a packet for a recipient TODO: temp
}

static void processDataPacket(Peer* restrict const peer, const XPacket* restrict const packet) {
    assert(packet->size);

    if (packet->sequence == peer->receiveSequence) // in order, expected
        enqueueReadyPacketBody(peer, packet);
    else if (packet->sequence > peer->receiveSequence) { // out of order, expected ones are missed
        const ushort copySize = sizeof(XPacket) + packet->size;
        XPacket* restrict const copy = malloc(copySize);
        memcpy(copy, packet, copySize);

        // TODO: replace with treemap so it be sorted
        vectorAddBack(peer->outOfOrderBuffer, copy); // TODO: we never *send* nacks and no actual misses detection; periodically send them in the background in updateInternals()
        // TODO: sort outOfOrderBuffer either here or in updateInternals()

        const ulong timestamp = currentTimeMillis(); // TODO: check for any existing missing sequences with the same numbers to avoid duplicating
        for (unsigned i = peer->receiveSequence; i < packet->sequence; i++) {
            MissingSequence* restrict const sequence = malloc(sizeof *sequence);
            sequence->sequence = i;
            sequence->discoveredAt = timestamp;
            sequence->retries = 0;
            vectorAddBack(peer->missingSequences, sequence);
        } // TODO: sort missingSequences or would they be monotonically increase always? Also the same for readyQueue
    } else ; // retransmitted, ignore here // TODO: retransmitted packets are lost here completely
} // TODO: we never process retransmitted packets!

// TODO: we never remove peers, never drop connections, due to lastActivity, sentAt timeouts or retries exhaustion
// TODO: report when a peer is removed

short transportReceive(const int socket, void* restrict const buffer, const ushort buffSize, Endpoint* restrict const endpoint) {
    assert(gInitialized && buffSize <= XPACKET_BODY_MAX_SIZE);

    constexpr ushort packetSize = sizeof(XPacket) + XPACKET_BODY_MAX_SIZE;
    XPacket* restrict const packet = xalloca2(packetSize);
    memset(packet, 0, packetSize);
    const ushort bytesRead = receivePacket(socket, endpoint, packet, XPACKET_BODY_MAX_SIZE);

    Peer* restrict peer;

    if (bytesRead) {
        peer = findOrAddPeer(endpoint); // TODO: if nothing has been read (no datagrams) then the endpoint will be empty so we need to skip this part
        peer->lastActivity = currentTimeMillis();

        // if (!bytesRead) {} // nothing has been read, skip or return 0
        if (bytesRead) {
            if (packet->magic == PACKET_MAGIC_DISCOVERY_BROADCAST) // TODO: these sockets are not joined into multicast group so they wouldn't ever receive broadcasts/multicasts - remove
                ; // nothing needed - lastActivity has already been updated // TODO: remove // TODO: unify discovery and transport modules
            else if (checkSetFlag(packet->flags, XPACKET_FLAG_NACK))
                processNack(socket, peer, packet); // TODO: try to receive a packet until it's actual data packet and loop while packets are nacks or else nonzero (ignore)
            // TODO: else if (checkSetFlag(packet->flags, XPACKET_FLAG_RETRANSMITTED)) <process the retransmittee prioritized regardless of its sequence - put to the outOfOrderBuffer and sort it then>; and also check retransmittees against duplication
            // TODO: but how to know when a retransmitted packet is no longer needed? - ah, we're the ones who decide whether we need the retransmission in the first place, until it has come we just don't move forward, got it... but if the retransmitted comes after the original has already come (just with a delay), or vice versa - original after retransmitted?
            // TODO: how not to deliver duplicates? - add counter of lastMaxSeqDelevered (to the outside) - if a duplicate is less - ignore it, otherwise it's not a duplicate
            else
                processDataPacket(peer, packet);
        } else ; // nothing has been received, try buffered packets

        // TODO: *--process--*
    } else {
        // static int counter; // initially zeroed
        // if (counter >= treemapCount(gPeers)) counter = 0;
        // peer = treemapGetIndexed(gPeers, counter++);
        // if (!peer) return 0;

        // TODO: just get a random next peer or through round robin - global iterator which iterates once each time here and when reaches end it resets and allows to "concurrently" modify the treemap
        peer = treemapSearchMinOrMax(gPeers, true, nullptr); // TODO: temp // TODO: what a mess!
        if (!peer) return 0; // no way to obtain an endpoint
    }

    ushort bodyBytesRead = 0;

    // TODO: maybe move this part upwards? ...and not calling recvfrom until the readyQueue is empty
    // TODO: if the ready packet has greater sequence than expected receiveSequence then still call recvfrom; if the recvfrom'ed new packet has the unexpected sequence put it to the outOfOrderBuffer and also sort it as the packet may actually have the sequence that is less (maybe ignore it then?); if the recvfrom'ed packet has the expected sequence - just return it and quit
    // TODO: yes --^ cuz the already received packets should be prioritized cuz they should've been sent earlier (but not always since udp packets can arrive completely out of order and earliest can theoretically arrive lastest)
    XPacketBody* restrict const readyBody = /*TODO: only if we haven't receive anything cuz otherwise that packet would be lost; if (!bytesRead) ...; or inside *--process--* we do memcpy(buffer, packet.body) and then return*/ dequeQueuePop(peer->readyQueue, false); // TODO: do we need to sort readyQueue?
    if (readyBody) {
        memcpy(buffer, readyBody->body, bodyBytesRead = min(buffSize, readyBody->size));
        free(readyBody);
    } else {
        assert(bytesRead || !bytesRead && !packet->size);
        memcpy(buffer, packet->body, bodyBytesRead = min(buffSize, packet->size)); // implicitly if bytesRead > 0 as packet-size would be zero otherwise
    }

    // TODO: so check the readyQueue first, loop until either he right sequence'd packed found or until there's no more to fetch from the queue then call recvfrom

    return bodyBytesRead;
}

testfun void $transportSimulatePacketsLoss() {
    // TODO
}

testfun void $transportSimulatePacketsDelayed() {
    // TODO
}

void transportQuit() {
    assert(gInitialized);
    gInitialized = false;

    treemapDestroy(gPeers);
}
