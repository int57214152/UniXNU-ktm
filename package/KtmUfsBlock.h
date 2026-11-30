// SPDX-License-Identifier: BSD-2-Clause-Patent
#pragma once

#include <IOKit/IOService.h>

using ReadBlocks = IOReturn (*)(uint64_t lba, uint32_t blocks, void *data);
using VerifyBlock = IOReturn (*)(const void *context, uint64_t block, const void *data, size_t length);

// Initialize the subclass after the original IOStorageFamily has registered.
kern_return_t ktmStorageInit();
IOService *ktmPublishUfsBlock(IOService *provider, const char *name, uint64_t offset, uint64_t size,
                             ReadBlocks read, VerifyBlock verify, const void *context);
void ktmQuiesceUfsBlock(IOService *service);
bool ktmUfsBlockMatchesVerifier(IORegistryEntry *entry, VerifyBlock verify, const void *context);
