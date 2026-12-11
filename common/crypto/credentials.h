// Copyright (C) 2026 Vadim Nikolaev (https://github.com/vadniks)
// This file is part of the Klenalo Project
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "crypto.h"

// Planned to be using systemd-creds

void credentialsInit();
void credentialsGlobalSignKey(CryptoKey* nullable restrict key, bool publicOrSecret); // null to zero out buffers
void credentialsSessionSignKey(CryptoKey* restrict key, bool publicOrSecret);
void credentialsExchangeSignKey(CryptoKey* restrict key, bool publicOrSecret);
void credentialsZeroOutKeys(CryptoKey* restrict const* restrict keys); // receives a null-terminated array of pointers to keys
#define credentialsZeroOutKeys(...) credentialsZeroOutKeys((CryptoKey* restrict const[]) {__VA_ARGS__, nullptr})
void credentialsQuit();
