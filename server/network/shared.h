// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include <ifaddrs.h>
#include <netdb.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <net/if.h>
#include <asm-generic/socket.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include "../../common/defs.h"

#define asSockaddrIn6(x) ((struct sockaddr_in6*) x)

enum {
    MAX_UDP_PAYLOAD_SIZE = 1400,
    MAX_TCP_PAYLOAD_SIZE = 1400
};

typedef enum {
    PACKET_MAGIC_DISCOVERY_BROADCAST
} PacketMagic;

// TODO: deprecate and typedef(struct in6_addr)
typedef union {
    struct in6_addr native;
    vec16uw vectorized;
} In6Addr;

typedef struct {
    char name[IF_NAMESIZE];
    unsigned index;
    In6Addr linkLocalAddress;
    unsigned mask;
} Interface;

typedef struct {
    In6Addr linkLocal;
    unsigned interfaceIndex;
} Address;
