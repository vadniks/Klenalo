// Copyright (C) 2024-2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include <ifaddrs.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/ip6.h>
#include <netinet/udp.h>
#include <netinet/tcp.h>
#include <net/if.h>
#include <arpa/inet.h>
#include <asm-generic/socket.h>
#include <linux/sockios.h>
#include <sys/ioctl.h>
#include <sys/epoll.h>
#include <poll.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <asm-generic/errno.h>
#include "../../common/defs.h"

enum {
    MAX_UDP_PAYLOAD_SIZE = 1400
};

typedef enum : ushort {
    PACKET_MAGIC_DISCOVERY_BROADCAST = 0xf5a0,
    PACKET_MAGIC_XPACKET = 0xfb23 // transport module's packet
} PacketMagic;

staticAssert(EWOULDBLOCK == EAGAIN);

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
    bool verified;
} DiscoveredNode;

typedef struct {
    In6Addr address;
    ushort port;
} Endpoint;
