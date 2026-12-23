// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include "shared.h"
#include "network.h"
#include "../../common/collections/vector.h"
#include "connections.h"

enum {
    SECONDS_BEFORE_KEEPALIVE_PROBE = 2,
    SECONDS_BETWEEN_SUBSEQUENT_KEEPALIVE_PROBES = 1,
    MAX_UNANSWERED_KEEPALIVE_PROBES = 2,
    SENT_DATA_UNACKNOWLEDGED_TIMEOUT_MILLIS = 2000,
    HOST_SOCKET_PORT = 8081,
    CONNECT_RETRY_TIMEOUT = 1000
};

typedef struct {
    In6Addr address;
    int socket; // -1 = failed to connect, retry
    ulong lastInteractionMillis; // through the network
    bool connected; // false=pending or true=connected or (false && socket < 0)=failed
} Connection;

static bool gInitialized = false;
static unsigned gInterfaceIndex = 0;
static int gHostSocket = 0;
static typed(Treemap* restrict, In6Addr, Connection* restrict) gOurConnectionsMap; // the connections this host has initiated with others
static typed(Treemap* restrict, In6Addr, Connection* restrict) gOthersConnectionsMap; // the connections other nodes have initiated with this host

static int createSocket() {
    int sock;
    assert((sock = socket(AF_INET6, SOCK_STREAM | SOCK_NONBLOCK, IPPROTO_TCP)) >= 0);

    constexpr int optval = 1;
    assert(!setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &optval, sizeof(int)));
    assert(!setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &optval, sizeof(int)));

    // dead after idle = whicheverLess(TCP_KEEPIDLE + (TCP_KEEPINTVL * TCP_KEEPCNT), TCP_USER_TIMEOUT)
    assert(!setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, anonVar(SECONDS_BEFORE_KEEPALIVE_PROBE), sizeof(int)));
    assert(!setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, anonVar(SECONDS_BETWEEN_SUBSEQUENT_KEEPALIVE_PROBES), sizeof(int)));
    assert(!setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, anonVar(MAX_UNANSWERED_KEEPALIVE_PROBES), sizeof(int)));
    assert(!setsockopt(sock, IPPROTO_TCP, TCP_USER_TIMEOUT, anonVar(SENT_DATA_UNACKNOWLEDGED_TIMEOUT_MILLIS), sizeof(int)));

    return sock;
}

static void createHostSocket() {
    gHostSocket = createSocket();

    const SockaddrIn6 addr = {
        AF_INET6,
        bswap((ushort) HOST_SOCKET_PORT),
        0,
        in6addr_any,
        gInterfaceIndex
    };
    assert(!bind(gHostSocket, (const Sockaddr* restrict) &addr, sizeof addr));

    assert(!listen(gHostSocket, SOMAXCONN));
}

void connectionsInit(const unsigned interfaceIndex) {
    assert(!gInitialized && networkInitialized());
    gInitialized = true;

    gInterfaceIndex = interfaceIndex;
    createHostSocket();

    gOurConnectionsMap = treemapCreate(free);
    gOthersConnectionsMap = treemapCreate(free);
}

static void tryInitiateConnection(Connection* restrict const connection) {
    if (connection->socket > 0) return; // already connected
    if (currentTimeMillis() - connection->lastInteractionMillis < CONNECT_RETRY_TIMEOUT) return; // wait a little
    connection->socket = createSocket();

    const SockaddrIn6 addr = {
        AF_INET6,
        bswap((ushort) HOST_SOCKET_PORT),
        0,
        connection->address,
        gInterfaceIndex
    };

    assert(connect(connection->socket, (const Sockaddr* restrict) &addr, sizeof addr) == -1); // should fail

    const bool pending = errno == EINPROGRESS; // with this error
    printf("connect to ");
    printMemory(&connection->address, 16, PRINT_MEMORY_MODE_IPV6, false);

    // if connect fails connection->socket = -1; then retry within timeout then abandon/delete
    if (pending)
        puts(" is pending");
    else {
        close(connection->socket);
        connection->socket = -1;
        puts(" failed");
    }

    connection->lastInteractionMillis = currentTimeMillis();
}

void connectionsTryConnectToNodes(typed(Treemap* restrict const, In6Addr, DiscoveredNode* restrict) nodesMap) {
    TreemapIterator* restrict iterator;
    treemapIterateBegin(nodesMap, iterator);

    DiscoveredNode* restrict node;
    while ((node = treemapIterate(iterator))) {
        if (!node->verified) {
            printf("unverified node ");
            printMemory(&node->address, 16, PRINT_MEMORY_MODE_IPV6, false);
            puts(" ignored");
            continue;
        }

        const ulong hash = hashValue(&node->address, sizeof(In6Addr));
        Connection* restrict connection = treemapSearchKey(gOurConnectionsMap, hash);
        // TODO: skip connecting to this node if this host has already accepted a connection from that node

        if (!connection) {
            connection = malloc(sizeof *connection);
            connection->address = node->address;
            connection->socket = -1;
            // connection->lastInteractionMillis = node->lastInteractionMillis;
            connection->connected = false;
            treemapInsert(gOurConnectionsMap, hash, connection);
        }

        tryInitiateConnection(connection);
    }

    treemapIterateEnd(iterator);

    //

    typed(Vector*, In6Addr) restrict const obsoleteConnectionsVector = vectorCreate(nullptr);

    TreemapIterator* restrict iterator2;
    treemapIterateBegin(gOurConnectionsMap, iterator2);

    Connection* restrict connection;
    while ((connection = treemapIterate(iterator2))) {
        const ulong hash = hashValue(&connection->address, sizeof(In6Addr));
        Connection* restrict connection2 = treemapSearchKey(nodesMap, hash);
        if (!connection2) vectorAddBack(obsoleteConnectionsVector, (void*) hash);
    }
    // if discoveredNodesMap lacks a node which is presented inside gConnectionsMap then the one in the latter needs to be deleted

    treemapIterateEnd(iterator2);

    for (int i = 0; vectorSize(obsoleteConnectionsVector); i++)
        treemapRemove(gOurConnectionsMap, (ulong) vectorGet(obsoleteConnectionsVector, i));

    vectorDestroy(obsoleteConnectionsVector);
}

static void checkPendingConnectionEstablishment(Connection* restrict const connection) {
    if (connection->socket <= 0) return; // skip unopened/closed/connect-failed connections
    if (connection->connected) return; // skip already connected ones

    struct pollfd pfd = {.fd = connection->socket, .events = POLLOUT};
    assert(poll(&pfd, 1, 0) >= 0); // zero timeout - don't block and retry later // TODO: close the socket if fails

    printf("connect to ");
    printMemory(&connection->address, 16, PRINT_MEMORY_MODE_IPV6, false);

    if (checkSetFlag(pfd.events, POLLOUT)) {
        int error = 0;
        unsigned errLen = sizeof(int);

        // assert(!getsockopt(connection->socket, SOL_SOCKET, SO_ERROR, &error, &errLen) || /errno == EINPROGRESS/ || errno == EAGAIN);

        if (getsockopt(connection->socket, SOL_SOCKET, SO_ERROR, &error, &errLen) < 0 || error != 0) {
            printf(" failed with errno=%d error=%d\n", errno, error);
            close(connection->socket);
            connection->socket = -1;
        } else {
            connection->connected = true;
            puts(" established");
        }

        connection->lastInteractionMillis = currentTimeMillis();
    } else {
        puts(" is still in progress");
        connection->lastInteractionMillis = currentTimeMillis();
    }
}

static void checkOurPendingConnections() {
    TreemapIterator* restrict iterator;
    treemapIterateBegin(gOurConnectionsMap, iterator);

    Connection* restrict connection;
    while ((connection = treemapIterate(iterator)))
        checkPendingConnectionEstablishment(connection);

    treemapIterateEnd(iterator);
}

static void acceptOthersConnections() {
    int socket = 0;
    SockaddrIn6 addr;
    unsigned addrlen = sizeof addr;

    // TODO: skip accepting a connection from this node if this host has already connected to that node
    // TODO: peek into the connections pending acceptation form other nodes to check their addresses to skip those with whom this host has already had established connection
    // TODO: dynamically filter out addresses this host has already connected to via socket setsockopt filter so to skip accepting the doubling connections
    // TODO: OR JUST USE UDP HAVING MAKING SURE THE PACKETS WOULD CERTAINLY ARRIVE TO THE DESTINATION IN ORDER (QUEUES)
    while ((socket = accept4(gHostSocket, (Sockaddr* restrict) &addr, &addrlen, O_NONBLOCK)) >= 0) {
        assert(addrlen == sizeof addr);
        assert(addr.sin6_scope_id == gInterfaceIndex);

        printf("accepted %u ", addr.sin6_port);
        printMemory(&addr.sin6_addr, 16, PRINT_MEMORY_MODE_IPV6, true);

        Connection* restrict const connection = malloc(sizeof *connection);
        connection->address = addr.sin6_addr;
        connection->socket = socket;
        connection->lastInteractionMillis = currentTimeMillis();
        connection->connected = true;
        treemapInsert(gOthersConnectionsMap, hashValue(&connection->address, sizeof(In6Addr)), connection);
    }

    assert(errno == EWOULDBLOCK);
}

void connectionsListen() {
    acceptOthersConnections();
    checkOurPendingConnections();
    // TODO: check others and ours after they have been established/accepted and delete them when they are closed by others
}

static void closeConnections() {
    TreemapIterator* restrict iterator;
    treemapIterateBegin(gOurConnectionsMap, iterator);

    Connection* restrict connection;
    while ((connection = treemapIterate(iterator)))
        close(connection->socket); // skip lastInteractionMillis as they are being freed next anyway
    // TODO: destroy connections here after close and not in the treemapDestroy

    treemapIterateEnd(iterator);

    //

    TreemapIterator* restrict iterator2;
    treemapIterateBegin(gOthersConnectionsMap, iterator2);

    Connection* restrict connection2;
    while ((connection2 = treemapIterate(iterator2)))
        close(connection2->socket); // skip lastInteractionMillis as they are being freed next anyway

    treemapIterateEnd(iterator2);
}

void connectionsQuit() {
    assert(gInitialized);
    gInitialized = false;

    closeConnections();
    treemapDestroy(gOthersConnectionsMap);
    treemapDestroy(gOurConnectionsMap);

    close(gHostSocket);
}
