// Read after kz/spu_ops.h in every file of the translated SPU programs on Linux (part of their precompiled header): calls that have a version by hand in the runtime. The headers in runtime/include stay as they are, see prefix.h.
#pragma once
#include "kz/spu_context.h"
extern "C" bool kz_probe_search(uint8_t* ls, const __m128i* registers); // runtime/src/probe_search.cpp
namespace kz {
constexpr bool spu_file_is(const char* file, const char* program) { while (*program) if (*file++ != *program++) return false; return *file == '_'; }
template <bool PROBES> __forceinline uint32_t spu_call_flow_here(SpuContext& c, uint8_t* ls, SpuFn f, uint32_t pc, uint32_t ret) {
    if constexpr (PROBES) if (pc == 0x42d0 && kz_probe_search(ls, (const __m128i*)&c.r[0])) return ret; // wws15, the search for the nearest light probes
    return spu_call_flow(c, ls, f, pc, ret);
}
}
#define spu_call_flow(c, ls, f, pc, ret) spu_call_flow_here<spu_file_is(__FILE_NAME__, "wws15")>(c, ls, f, pc, ret)
