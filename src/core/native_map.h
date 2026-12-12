// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <span>
#include <unordered_map>

#include "resolver.h"

namespace leonida {

// Builds the native hash -> handler RVA map the way Worldsmith does (worldsmith by worldsmithh,
// GPL-3.0-or-later; design reused, see docs/worldsmith-architecture.md §4):
//  - walk `pdata`, the image's exception directory, as 12-byte RUNTIME_FUNCTION records
//    (begin RVA, end RVA, unwind RVA);
//  - keep functions that lie inside `code` (normally the .text section) and are >= 0x10 bytes;
//  - in the first min(len, 0x50) bytes find `83 79 10 00` (cmp dword [rcx+0x10], 0: argc < 0);
//  - within the next 12 bytes find `js` (`78 rel8` or `0F 88 rel32`);
//  - at the js target (24 readable bytes inside `code`) find `48|49 B8..BF imm64` (movabs) in the
//    first 14 bytes: the imm64 is the hash, the function begin is the handler;
//  - drop hashes found more than once.
// Every read is bounds-checked against one region of `code`; a function or target that is not
// fully inside a single region is skipped.
std::unordered_map<uint64_t, uint32_t> ParseNativeHandlers(std::span<const uint8_t> pdata,
                                                           std::span<const ScanRegion> code);

}  // namespace leonida
