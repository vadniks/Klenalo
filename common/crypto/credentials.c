// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <string.h>
#include "credentials.h"

static atomic bool gInitialized = false;
static struct {char* restrict data; unsigned size;} gCredentials = {nullptr, 0};

// TODO: store them in a OS Keystore
static CryptoKey gSessionExchangePublicKey, gSessionExchangeSecretKey; // session = a program's entire existence once started until exit
static CryptoKey gSessionSignPublicKey, gSessionSignSecretKey; // session = a program's entire existence once started until exit

static void pullPermanentCredentials() {
    int open(const char* file, int oflag, ...); // so Reshaper wouldn't show an error here due to clang's internal overloads
    const int fd = open("credentials.table", O_RDONLY);
    assert(fd > 0);

    struct stat st;
    assert(!fstat(fd, &st));

    assert(gCredentials.size = (unsigned) st.st_size);
    assert(gCredentials.data = mmap(nullptr, gCredentials.size, PROT_READ, MAP_PRIVATE, fd, 0));

    close(fd);
}

static void setupEphemeralCredentials() {
    cryptoExchangeKeypair(&gSessionExchangePublicKey, &gSessionExchangeSecretKey);
    cryptoSignKeypair(&gSessionSignPublicKey, &gSessionSignSecretKey);
}

void credentialsInit() {
    assert(!gInitialized);
    gInitialized = true;

    pullPermanentCredentials();
    setupEphemeralCredentials();
}

static byte asciiCharToHexDigit(const char c) {
    byte result = 0;
    if (inRange('0', c, '9')) result = (byte) (c - '0');
    else if (inRange('a', c, 'f')) result = (byte) (c - 'a' + 10);
    else assert(false);
    return result;
}

static void hexdumpToBytes(byte* restrict const buffer, const int bufferSize, const char* restrict const string) {
    const int stringSize = bufferSize * 2;
    for (int i = 0; i < stringSize; i += 2) {
        const byte highHexDigit = asciiCharToHexDigit(string[i]);
        const byte lowHexDigit = asciiCharToHexDigit(string[i + 1]);
        buffer[i / 2] = (byte) (highHexDigit << (byte) 4) | lowHexDigit;
    }
}

static void findHexdumpedValue(void* restrict const buffer, const int size, const char* restrict const key) {
    const char* restrict const position = strstr(gCredentials.data, key); // key=value, key=[chars], value=[bytes where each is represented by two hex digits ab=0xab]
    assert(position);
    hexdumpToBytes(buffer, size, position + 1ul + strlen(key));
}

void credentialsGlobalSignKey(CryptoKey* nullable restrict const key, const bool publicOrSecret) {
    static CryptoKey pk = {}, sk = {};
    static bool loadedPk = false, loadedSk = false;

    if (!key) {
        cryptoZeroMemory(&pk, sizeof pk);
        cryptoZeroMemory(&sk, sizeof sk);
        loadedPk = loadedSk = false;
        return;
    }

    if (publicOrSecret && loadedPk) {
        *key = pk;
        return;
    }
    if (!publicOrSecret && loadedSk) {
        *key = sk;
        return;
    }

    void* restrict buffer;
    int size;
    const char* restrict needle;

    if (publicOrSecret) {
        buffer = &pk;
        size = sizeof pk;
        needle = "globalPublicSignKey";
    } else {
        buffer = &sk;
        size = sizeof sk;
        needle = "globalSecretSignKey";
    }

    findHexdumpedValue(buffer, size, needle);

    if (publicOrSecret) {
        *key = pk;
        loadedPk = true;
    } else {
        *key = sk;
        loadedSk = true;
    }
}

void credentialsSessionSignKey(CryptoKey* restrict const key, const bool publicOrSecret) {
    *key = publicOrSecret ? gSessionSignPublicKey : gSessionSignSecretKey;
}

void credentialsExchangeSignKey(CryptoKey* restrict const key, const bool publicOrSecret) {
    *key = publicOrSecret ? gSessionExchangePublicKey : gSessionExchangeSecretKey;
}

#undef credentialsZeroOutKeys
void credentialsZeroOutKeys(CryptoKey* restrict const* restrict const keys) {
    constexpr int limit = 5;
    for (int i = 0; keys[i] && i < limit; i++)
        cryptoZeroMemory(keys[i], sizeof(CryptoKey));
}

static void dropEphemeralCredentials() {
    credentialsZeroOutKeys((CryptoKey* restrict const[]) {
        &gSessionExchangePublicKey,
        &gSessionExchangeSecretKey,
        &gSessionSignPublicKey,
        &gSessionSignSecretKey,
        nullptr
    });
}

static void dropPermanentCredentials() {
    credentialsGlobalSignKey(nullptr, false);
    // cryptoZeroMemory(gCredentials.data, gCredentials.size); // unnecessary and impossible on readonly memory mappings
    assert(!munmap(gCredentials.data, gCredentials.size));
}

void credentialsQuit() {
    assert(gInitialized);
    gInitialized = false;

    dropEphemeralCredentials();
    dropPermanentCredentials();
}
