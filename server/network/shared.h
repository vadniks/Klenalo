// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include <ifaddrs.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <net/if.h>
#include <asm-generic/socket.h>
#include <sys/ioctl.h>
// #include <sys/epoll.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h> // thread local
#include <asm-generic/errno.h>
#include "../../common/defs.h"

enum {
    MAX_UDP_PAYLOAD_SIZE = 1400,
    MAX_TCP_PAYLOAD_SIZE = 1400
};

typedef enum {
    PACKET_MAGIC_DISCOVERY_BROADCAST
} PacketMagic;

typedef struct sockaddr mayAlias Sockaddr;
typedef struct sockaddr_in6 mayAlias SockaddrIn6;
typedef struct in6_addr In6Addr;

typedef struct {
    char name[IF_NAMESIZE];
    unsigned index;
    In6Addr linkLocalAddress;
    unsigned mask;
} Interface;

#define asSockaddrIn6(x) ((SockaddrIn6*) x)

typedef struct {
    In6Addr address;
    ulong lastInteractionMillis; // through the network
    bool verified;
} DiscoveredNode;

typedef struct {
    In6Addr address;
    ushort port;
} Endpoint;
