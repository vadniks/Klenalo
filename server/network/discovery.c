// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "../../common/crypto/crypto.h"
#include "../../common/crypto/credentials.h"
#include "../../common/collections/treemap.h"
#include "../../common/collections/vector.h"
#include "../../common/collections/deque.h"
#include "shared.h"
#include "network.h"
#include "discovery.h"

enum {
    LISTENING_PORT = 8080,
    BUFFER_SIZE = 256,
    PING_PACKET_MAGIC = 0,
    PONG_PACKET_MAGIC = 1
};

typedef struct xpacked {
    long magic;
    byte version;
    CryptoKey exchangePublicKey,  signPublicKey; // node's public keys (differs in underlying algorithms)
    CryptoSignature nodeSignature, globalSignature; // inner - signed with node's public & secret key, outer - with global keys;
} PingPongPacket;

typedef struct {
    PingPongPacket packet;
    struct in6_addr address;
} DeferredPongPacket;

typedef enum {
    DISCOVERED_STATE_PING_RECEIVED_UNVERIFIED,
    DISCOVERED_STATE_PING_RECEIVED_VERIFICATION_FAILED,
    DISCOVERED_STATE_VERIFIED_PONG_SENT,
    DISCOVERED_STATE_PONG_RECEIVED_KEY_EXCHANGE_FAILED,
    DISCOVERED_STATE_PING_PONGED
} DiscoveredState;

typedef struct {
    struct in6_addr address;
    DiscoveredState state;
    // ulong lastActionMillis; // TODO: track timeouts for retries
    CryptoKey sendKey, receiveKey; // TODO: store key in memery in encrypted form
} DiscoveredNode;

// TODO: add "pulse" packet/message to check if a node is still online and sent every certain interval
// TODO: add "discoveryCompleted" packet/magic/message to actually verify each side has succeeded and embed a personal certificate/publickey into it

static constexpr struct in6_addr MULTICAST_ADDR = {{.__u6_addr32 = {bswap(0xff020000), 0, 0, bswap(1)}}};
static constexpr CryptoKeyContext CONNECTION_KEYS_CONTEXT = {49, 210, 167, 215, 104, 101, 96, 217, 204, 70, 176, 188, 152, 250, 67, 252};
static constexpr int PING_PONG_PACKET_PAYLOAD_UNSIGNED_SIZE = sizeof(PingPongPacket) - 2 * sizeof(CryptoSignature);
static constexpr int PING_PONG_PACKET_PAYLOAD_NODE_SIGNED_SIZE = sizeof(PingPongPacket) - sizeof(CryptoSignature);

static bool gInitialized = false;
static int gListenerSocket = 0; // listens for others
static int gInquirerSocket = 0; // pings
static struct in6_addr gHostAddress = {};
static unsigned gInterfaceIndex = 0;
static typed(Deque* restrict, DeferredPongPacket* restrict) gDeferredPongPacketsQueue = nullptr;
static typed(Treemap* restrict, struct in6_addr, DiscoveredNode* restrict) gDiscoveredNodesMap = nullptr;

static typed(Vector*, Interface* restrict) queryInterfaces();
static void createListener();
static void createInquirer();

void discoveryInit() {
    assert(!gInitialized && networkInitialized());
    gInitialized = true;

    Vector* restrict const interfaces = queryInterfaces();
    const Interface* restrict const interface = vectorGet(interfaces, 0);
    const Address host = {interface->linkLocalAddress, interface->index};
    vectorDestroy(interfaces);

    gHostAddress = host.linkLocal.native;
    gInterfaceIndex = host.interfaceIndex;

    createListener();
    createInquirer();

    gDeferredPongPacketsQueue = dequeCreate(free);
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

        const struct sockaddr* restrict const interfaceAddress = ifa->ifa_addr;

        if (interfaceAddress->sa_family == AF_PACKET) {
            Interface* restrict const interface = malloc(sizeof *interface);
            strncpy(interface->name, ifa->ifa_name, sizeof interface->name);
            interface->index = if_nametoindex(interface->name);
            interface->mask = 0;

            assert(treemapInsert(interfacesMap, hashValue(interface->name, sizeof interface->name), interface));
        } else if (interfaceAddress->sa_family == AF_INET6) {
            Interface* restrict const interface = treemapSearchKey(interfacesMap, hashValue(ifa->ifa_name, sizeof interface->name));

            const struct in6_addr addr = asSockaddrIn6(ifa->ifa_addr)->sin6_addr;
            const struct in6_addr netmask = asSockaddrIn6(ifa->ifa_netmask)->sin6_addr;

            byte mask = 0;
            for (int j = 0; j < (int) sizeof netmask.s6_addr; mask += popcount(netmask.s6_addr[j]), j++) {}

            if ((addr.s6_addr32[0] & bswap(0xffc00000)) == bswap(0xfe800000)) {
                interface->linkLocalAddress.native = addr;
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

    const struct sockaddr_in6 addr = {
        AF_INET6,
        bswap((ushort) LISTENING_PORT),
        0,
        in6addr_any,
        gInterfaceIndex
    };
    assert(!bind(gListenerSocket, (const struct sockaddr* restrict) &addr, sizeof addr));

    const struct ipv6_mreq request = {MULTICAST_ADDR, gInterfaceIndex};
    assert(!setsockopt(gListenerSocket, IPPROTO_IPV6, IPV6_JOIN_GROUP, &request, sizeof request));
}

static void createInquirer() {
    assert((gInquirerSocket = socket(AF_INET6, SOCK_DGRAM | SOCK_NONBLOCK, IPPROTO_UDP)) >= 0);
    assert(!setsockopt(gInquirerSocket, IPPROTO_IPV6, IPV6_MULTICAST_IF, &gInterfaceIndex, sizeof(unsigned)));

    const struct sockaddr_in6 addr = {
        AF_INET6,
        0,
        0,
        MULTICAST_ADDR,
        gInterfaceIndex
    };
    assert(!bind(gInquirerSocket, (const struct sockaddr* restrict) &addr, sizeof addr));
}

static bool isLoopback(const struct in6_addr* restrict const addr) {
    const struct in6_addr loopback = {.__in6_u.__u6_addr32 = {0, 0, 0, bswap(1)}};
    return equals(addr, &loopback, sizeof loopback);
}

static bool isThisHost(const struct in6_addr* restrict const addr) {
    return equals(&gHostAddress, addr, sizeof gHostAddress);
}

static void processIncomingPing(const struct sockaddr_in6* restrict const addr, const PingPongPacket* restrict const pingPacket) {
    printf("ping from %hu ", addr->sin6_port); printMemory(&addr->sin6_addr, sizeof(struct in6_addr), PRINT_MEMORY_MODE_IPV6, true);

    DiscoveredNode* restrict const node = malloc(sizeof *node);
    node->state = DISCOVERED_STATE_PING_RECEIVED_UNVERIFIED;
    node->address = addr->sin6_addr;
    node->sendKey = node->receiveKey = (CryptoKey) {};
    if (!treemapInsert(gDiscoveredNodesMap, hashValue(&addr->sin6_addr, sizeof(struct in6_addr)), node)) {
        free(node);
        puts("ping - the node has already been sent with pong or discarded"); // TODO: what if pinged and no response received within a timeout? - retry until pong received
        return;
    }

    CryptoKey globalSignPublicKey, globalSignSecretKey;
    credentialsGlobalSignKey(&globalSignPublicKey, true);
    credentialsGlobalSignKey(&globalSignSecretKey, false);

    CryptoKey sessionSignPublicKey, sessionSignSecretKey;
    credentialsSessionSignKey(&sessionSignPublicKey, true);
    credentialsSessionSignKey(&sessionSignSecretKey, false);

    CryptoKey sessionExchangePublicKey, sessionExchangeSecretKey;
    credentialsExchangeSignKey(&sessionExchangePublicKey, true);
    credentialsExchangeSignKey(&sessionExchangeSecretKey, false);

    bool verified = cryptoSignVerify(&pingPacket->globalSignature, pingPacket, PING_PONG_PACKET_PAYLOAD_NODE_SIGNED_SIZE, &globalSignPublicKey);
    verified &= cryptoSignVerify(&pingPacket->nodeSignature, pingPacket, PING_PONG_PACKET_PAYLOAD_UNSIGNED_SIZE, &pingPacket->signPublicKey);

    if (verified) {
        node->state = DISCOVERED_STATE_VERIFIED_PONG_SENT;

        DeferredPongPacket* restrict const deferred = malloc(sizeof *deferred);
        deferred->packet = (PingPongPacket) {PONG_PACKET_MAGIC, PROGRAM_VERSION, sessionExchangePublicKey, sessionSignPublicKey, {}, {}};
        cryptoSign(&deferred->packet.nodeSignature, &deferred->packet, PING_PONG_PACKET_PAYLOAD_UNSIGNED_SIZE, &sessionSignPublicKey, &sessionSignSecretKey);
        cryptoSign(&deferred->packet.globalSignature, &deferred->packet, PING_PONG_PACKET_PAYLOAD_NODE_SIGNED_SIZE, &globalSignPublicKey, &globalSignSecretKey);
        deferred->address = addr->sin6_addr;
        dequeQueuePush(gDeferredPongPacketsQueue, deferred);

        puts("ping - completed");
    } else {
        node->state = DISCOVERED_STATE_PING_RECEIVED_VERIFICATION_FAILED;
        puts("ping - unverified"); // else ignore this node
    }

    credentialsZeroOutKeys(
        &globalSignPublicKey,
        &globalSignSecretKey,
        &sessionSignPublicKey,
        &sessionSignSecretKey,
        &sessionExchangePublicKey,
        &sessionExchangeSecretKey
    );
}

static void processIncomingPong(const struct sockaddr_in6* restrict const addr, const PingPongPacket* restrict const packet) {
    printf("pong from %hu ", addr->sin6_port); printMemory(&addr->sin6_addr, sizeof(struct in6_addr), PRINT_MEMORY_MODE_IPV6, true);

    DiscoveredNode* restrict const node = treemapSearchKey(gDiscoveredNodesMap, hashValue(&addr->sin6_addr, sizeof(struct in6_addr)));
    if (!node) {
        puts("pong - no associated node");
        return;
    }
    if (node->state != DISCOVERED_STATE_VERIFIED_PONG_SENT) {
        puts("pong - wrong node's state"); // already completed
        return;
    }

    CryptoKey sessionExchangeSecretKey;
    credentialsExchangeSignKey(&sessionExchangeSecretKey, false);
    CryptoKey connectionKey;
    const bool successful = cryptoExchangeKey(&connectionKey, &packet->exchangePublicKey, &sessionExchangeSecretKey);
    credentialsZeroOutKeys(&sessionExchangeSecretKey);

    if (!successful) {
        node->state = DISCOVERED_STATE_PONG_RECEIVED_KEY_EXCHANGE_FAILED;
        puts("pong - key exchange failed"); // retry
        return;
    }

    CryptoExpandedKey expanded;
    cryptoExpandKey(&expanded, &connectionKey, &CONNECTION_KEYS_CONTEXT);

    puts("pong - completed");
    printMemory(&expanded, sizeof expanded, PRINT_MEMORY_MODE_HEXDUMP, true);
    // TODO: issue a unique token to each ponged node to serve as a verification stamp from the ponger to skip embedding a personal certificate in every packet in the future

    node->state = DISCOVERED_STATE_PING_PONGED;
    node->sendKey = expanded.sendKey;
    node->receiveKey = expanded.receiveKey;

    cryptoZeroMemory(&expanded, sizeof expanded);
}

void discoveryListen() {
    assert(gInitialized && networkInitialized());

    byte buffer[BUFFER_SIZE] = {}; // TODO: select/poll/epoll
    int readSize = 0;

     while (true) {
         struct sockaddr_in6 addr;
         memset(&addr, 0xff, sizeof addr);
         unsigned socklen = sizeof addr;
         readSize = (int) recvfrom(gListenerSocket, buffer, sizeof buffer, 0, (struct sockaddr* restrict) &addr, &socklen);

         if (readSize < 0 && errno == EWOULDBLOCK) break; // EWOULDBLOCK = EAGAIN
         else if (readSize < 0) assert(false);
         else if (readSize == 0 || addr.sin6_family != AF_INET6) continue;

         if (readSize == sizeof(PingPongPacket) && !isLoopback(&addr.sin6_addr) && !isThisHost(&addr.sin6_addr)) {
             const auto* restrict const packet = (PingPongPacket* restrict) buffer;
             assert(addr.sin6_scope_id == gInterfaceIndex);

             switch (packet->magic) {
                 case PING_PACKET_MAGIC: processIncomingPing(&addr, packet); break;
                 case PONG_PACKET_MAGIC: processIncomingPong(&addr, packet); break;
                 default: puts("listen unknown"); break;
             }
         }
     }
}

void discoveryPing() {
    assert(gInitialized && networkInitialized());

    CryptoKey globalSignPublicKey, globalSignSecretKey;
    credentialsGlobalSignKey(&globalSignPublicKey, true);
    credentialsGlobalSignKey(&globalSignSecretKey, false);

    CryptoKey sessionSignPublicKey, sessionSignSecretKey;
    credentialsSessionSignKey(&sessionSignPublicKey, true);
    credentialsSessionSignKey(&sessionSignSecretKey, false);

    CryptoKey sessionExchangePublicKey, sessionExchangeSecretKey;
    credentialsExchangeSignKey(&sessionExchangePublicKey, true);
    credentialsExchangeSignKey(&sessionExchangeSecretKey, false);

    PingPongPacket packet = {PING_PACKET_MAGIC, PROGRAM_VERSION, sessionExchangePublicKey, sessionSignPublicKey, {}, {}};
    cryptoSign(&packet.nodeSignature, &packet, PING_PONG_PACKET_PAYLOAD_UNSIGNED_SIZE, &sessionSignPublicKey, &sessionSignSecretKey);
    cryptoSign(&packet.globalSignature, &packet, PING_PONG_PACKET_PAYLOAD_NODE_SIGNED_SIZE, &globalSignPublicKey, &globalSignSecretKey);

    credentialsZeroOutKeys(
        &globalSignPublicKey,
        &globalSignSecretKey,
        &sessionSignPublicKey,
        &sessionSignSecretKey,
        &sessionExchangePublicKey,
        &sessionExchangeSecretKey
    );

    //

    assert(sendto(
        gInquirerSocket,
        &packet,
        sizeof packet,
        0,
        (struct sockaddr* restrict) &(struct sockaddr_in6) {
            AF_INET6,
            bswap((ushort) LISTENING_PORT),
            0,
            MULTICAST_ADDR,
            gInterfaceIndex
        },
        sizeof(struct sockaddr_in6)
    ) == sizeof packet);
}

void discoveryPong() {
    assert(gInitialized && networkInitialized());

    while (dequeQueuePeek(gDeferredPongPacketsQueue)) {
        DeferredPongPacket* restrict const deferred = dequeQueuePop(gDeferredPongPacketsQueue, false);

        assert(sendto(
            gInquirerSocket,
            &deferred->packet,
            sizeof(PingPongPacket),
            0,
            (struct sockaddr* restrict) &(struct sockaddr_in6) {
                AF_INET6,
                bswap((ushort) LISTENING_PORT),
                0,
                deferred->address,
                gInterfaceIndex
            },
            sizeof(struct sockaddr_in6)
        ) == sizeof(PingPongPacket));

        free(deferred);
    }
}

void discoveryQuit() {
    assert(gInitialized);
    gInitialized = false;

    treemapDestroy(gDiscoveredNodesMap);
    dequeDestroy(gDeferredPongPacketsQueue);

    close(gListenerSocket);
    close(gInquirerSocket);
}
