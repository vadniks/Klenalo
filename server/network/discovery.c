// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../../common/crypto/crypto.h"
#include "../../common/crypto/credentials.h"
#include "../../common/collections/vector.h"
#include "transport.h"
#include "network.h"
#include "discovery.h"

enum {
    LISTENING_PORT = 8080,
    BUFFER_SIZE = 256
};

typedef struct xpacked {
    ushort magic;
    CryptoSignature globalSignature; // either global or admin's signature
} DiscoveryBroadcastPacket;

static constexpr In6Addr MULTICAST_ADDR = {{.__u6_addr32 = {bswap(0xff020000), 0, 0, bswap(1)}}};
static constexpr int DISCOVERY_BROADCAST_PACKET_PAYLOAD_SIZE = sizeof(DiscoveryBroadcastPacket) - sizeof(CryptoSignature);

static bool gInitialized = false;
static int gListenerSocket = 0; // listens for others // TODO: do we actually need two sockets for this?
static int gInquirerSocket = 0; // broadcasts
static In6Addr gHostAddress = {};
static unsigned gInterfaceIndex = 0;
static typed(Treemap* restrict, In6Addr, DiscoveredNode* restrict) gDiscoveredNodesMap = nullptr;

static typed(Vector*, Interface* restrict) queryInterfaces();
static void createListener();
static void createInquirer();

void discoveryInit() {
    assert(!gInitialized && networkInitialized());
    gInitialized = true;

    Vector* restrict const interfaces = queryInterfaces();
    const Interface* restrict const interface = vectorGet(interfaces, 0); // first nonloopback interface
    gHostAddress = interface->linkLocalAddress;
    gInterfaceIndex = interface->index;
    vectorDestroy(interfaces);

    createListener();
    createInquirer();

    gDiscoveredNodesMap = treemapCreate(free);
}

static typed(Vector*, Interface* restrict) queryInterfaces() {
    struct ifaddrs* restrict addrs;
    assert(!getifaddrs((void* restrict) &addrs));

    typed(Treemap* restrict, Interface* restrict) const interfacesMap = treemapCreate(nullptr);

    for (const struct ifaddrs* restrict ifa = addrs; ifa; ifa = ifa->ifa_next) {
        if (!(ifa->ifa_flags & IFF_UP) ||
            !(ifa->ifa_flags & IFF_RUNNING) ||
            ifa->ifa_flags & IFF_LOOPBACK) continue;

        const Sockaddr* restrict const interfaceAddress = ifa->ifa_addr;

        if (interfaceAddress->sa_family == AF_PACKET) {
            Interface* restrict const interface = malloc(sizeof *interface);
            strncpy(interface->name, ifa->ifa_name, sizeof interface->name);
            interface->index = if_nametoindex(interface->name);
            interface->mask = 0;

            assert(!treemapInsert(interfacesMap, hashValue(interface->name, sizeof interface->name), interface));
        } else if (interfaceAddress->sa_family == AF_INET6) {
            Interface* restrict const interface = treemapSearchKey(interfacesMap, hashValue(ifa->ifa_name, sizeof interface->name));

            const In6Addr addr = asSockaddrIn6(ifa->ifa_addr)->sin6_addr;
            const In6Addr netmask = asSockaddrIn6(ifa->ifa_netmask)->sin6_addr;

            byte mask = 0;
            for (int j = 0; j < (int) sizeof netmask.s6_addr; mask += popcount(netmask.s6_addr[j]), j++) {}

            if ((addr.s6_addr32[0] & bswap(0xffc00000)) == bswap(0xfe800000)) {
                interface->linkLocalAddress = addr;
                interface->mask = mask;
            }
        }
    }
    freeifaddrs(addrs);

    typed(Vector* restrict, Interface* restrict) const interfacesVector = vectorCreate(free);

    TreemapIterator* restrict iterator;
    treemapIterateBegin(interfacesMap, iterator);
    Interface* restrict interface;
    while ((interface = treemapIterate(iterator)))
        vectorAddBack(interfacesVector, interface);
    treemapIterateEnd(iterator);

    treemapDestroy(interfacesMap);
    return interfacesVector;
}

static void createListener() {
    assert((gListenerSocket = socket(AF_INET6, SOCK_DGRAM | SOCK_NONBLOCK, IPPROTO_UDP)) >= 0);
    assert(!setsockopt(gListenerSocket, SOL_SOCKET, SO_REUSEADDR, anonVar(1), sizeof(int)));
    assert(!setsockopt(gListenerSocket, IPPROTO_IPV6, IPV6_V6ONLY, anonVar(1), sizeof(int)));
    assert(!setsockopt(gListenerSocket, IPPROTO_IPV6, IPV6_DONTFRAG, anonVar(1), sizeof(int)));

    const SockaddrIn6 addr = {
        AF_INET6,
        bswap((ushort) LISTENING_PORT),
        0,
        in6addr_any,
        gInterfaceIndex
    };
    assert(!bind(gListenerSocket, (const Sockaddr* restrict) &addr, sizeof addr));

    const struct ipv6_mreq request = {MULTICAST_ADDR, gInterfaceIndex};
    assert(!setsockopt(gListenerSocket, IPPROTO_IPV6, IPV6_JOIN_GROUP, &request, sizeof request));
}

static void createInquirer() {
    assert((gInquirerSocket = socket(AF_INET6, SOCK_DGRAM | SOCK_NONBLOCK, IPPROTO_UDP)) >= 0);
    assert(!setsockopt(gInquirerSocket, IPPROTO_IPV6, IPV6_MULTICAST_IF, &gInterfaceIndex, sizeof(unsigned)));
    assert(!setsockopt(gInquirerSocket, IPPROTO_IPV6, IPV6_V6ONLY, anonVar(1), sizeof(int)));
    assert(!setsockopt(gInquirerSocket, IPPROTO_IPV6, IPV6_DONTFRAG, anonVar(1), sizeof(int)));

    const SockaddrIn6 addr = {
        AF_INET6,
        0,
        0,
        MULTICAST_ADDR,
        gInterfaceIndex
    };
    assert(!bind(gInquirerSocket, (const Sockaddr* restrict) &addr, sizeof addr));
}

static bool isLoopback(const In6Addr* restrict const addr) {
    const In6Addr loopback = {.__in6_u.__u6_addr32 = {0, 0, 0, bswap(1)}};
    return equals(addr, &loopback, sizeof loopback);
}

static bool isThisHost(const In6Addr* restrict const addr) {
    return equals(&gHostAddress, addr, sizeof gHostAddress);
}

static void processReceivedDiscoveryBroadcast(const SockaddrIn6* restrict const addr, const DiscoveryBroadcastPacket* restrict const packet) {
    const ulong hash = hashValue(&addr->sin6_addr, sizeof(In6Addr));

    DiscoveredNode* restrict previouslyFound;
    if ((previouslyFound = treemapSearchKey(gDiscoveredNodesMap, hash))) {
        printf("discovery previously found ignored %hu ", addr->sin6_port);
        printMemory(&addr->sin6_addr, 16, PRINT_MEMORY_MODE_IPV6, true);

        assert(equals(&previouslyFound->address, &addr->sin6_addr, sizeof(In6Addr)));

        transportDiscoveryBroadcastReceived(&(Endpoint) {addr->sin6_addr, addr->sin6_port});
        return;
    }

    CryptoKey globalSignPublicKey;
    credentialsGlobalSignKey(&globalSignPublicKey, true);
    const bool verified = cryptoSignVerify(&packet->globalSignature, packet, DISCOVERY_BROADCAST_PACKET_PAYLOAD_SIZE, &globalSignPublicKey);
    credentialsZeroOutKeys(&globalSignPublicKey);

    DiscoveredNode* restrict const node = malloc(sizeof *node);
    node->address = addr->sin6_addr;
    node->verified = verified;
    treemapInsert(gDiscoveredNodesMap, hash, node);

    printf("discovery found %hu ", addr->sin6_port);
    printMemory(&addr->sin6_addr, 16, PRINT_MEMORY_MODE_IPV6, true);
}

// TODO: eventually remove nodes from the discoveredNodes, when transport reports this node no longer responds

void discoveryListen() {
    assert(gInitialized && networkInitialized());

    byte buffer[BUFFER_SIZE] = {}; // TODO: select/poll/epoll
    int readSize = 0;

     while (true) {
         SockaddrIn6 addr;
         unsigned socklen = sizeof addr;
         readSize = (int) recvfrom(gListenerSocket, buffer, sizeof buffer, 0, (Sockaddr* restrict) &addr, &socklen);
         assert(socklen == sizeof addr);

         if (readSize < 0 && errno == EWOULDBLOCK) break;
         else if (readSize < 0) assert(false);
         else if (readSize == 0 || addr.sin6_family != AF_INET6) continue;

         if (readSize == sizeof(DiscoveryBroadcastPacket) && !isLoopback(&addr.sin6_addr) && !isThisHost(&addr.sin6_addr)) {
             const auto* restrict const packet = (DiscoveryBroadcastPacket* restrict) buffer;
             assert(addr.sin6_scope_id == gInterfaceIndex);

             switch (packet->magic) {
                 case PACKET_MAGIC_DISCOVERY_BROADCAST: processReceivedDiscoveryBroadcast(&addr, packet); break;
                 default: puts("listen unknown"); break;
             }
         }
     }
}

void discoveryBroadcast() {
    assert(gInitialized && networkInitialized());

    CryptoKey globalSignPublicKey, globalSignSecretKey;
    credentialsGlobalSignKey(&globalSignPublicKey, true);
    credentialsGlobalSignKey(&globalSignSecretKey, false);

    DiscoveryBroadcastPacket packet = {PACKET_MAGIC_DISCOVERY_BROADCAST, PROGRAM_VERSION, {}};
    cryptoSign(&packet.globalSignature, &packet, DISCOVERY_BROADCAST_PACKET_PAYLOAD_SIZE, &globalSignPublicKey, &globalSignSecretKey);

    credentialsZeroOutKeys(&globalSignPublicKey, &globalSignSecretKey);

    assert(sendto(
        gInquirerSocket,
        &packet,
        sizeof packet,
        MSG_NOSIGNAL | MSG_DONTROUTE | MSG_CONFIRM, // don't raise signals on failures (although it's for tcp only) and don't use default gateway for routing and don't check destination's reachability
        (Sockaddr* restrict) &(SockaddrIn6) {
            AF_INET6,
            bswap((ushort) LISTENING_PORT),
            0,
            MULTICAST_ADDR,
            gInterfaceIndex
        },
        sizeof(SockaddrIn6)
    ) == sizeof packet);
}

unsigned discoveryInterfaceIndex() {
    return gInterfaceIndex;
}

static void* discoveredNodeCopy(const void* restrict const other) {
    const DiscoveredNode* restrict const src = other;
    DiscoveredNode* restrict const copy = malloc(sizeof *copy);
    copy->address = src->address;
    copy->verified = src->verified;
    return copy;
}

typed(Treemap*, In6Addr, DiscoveredNode* restrict) discoveryDiscoveredNodes() {
    assert(gInitialized && networkInitialized());
    return treemapCopy(gDiscoveredNodesMap, discoveredNodeCopy);
}

void discoveryQuit() {
    assert(gInitialized);
    gInitialized = false;

    treemapDestroy(gDiscoveredNodesMap);

    close(gListenerSocket);
    close(gInquirerSocket);
}
