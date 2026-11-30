#ifndef SPIKE_TIMING_READ_ALLOCATION_HPP
#define SPIKE_TIMING_READ_ALLOCATION_HPP
#include "write_transaction.hpp"
#include <merlin_timing/engine.hpp>
namespace spike_timing {
// Optional source-owned replacement route. Ordinary SharedEffects and the
// write service layouts are unchanged. Only the immediately preceding native
// access may issue this batch; take() transfers its single ownership once.
struct ReadAllocation {
 WriteMiss miss;
 std::optional<VictimProbe>victim;
 // The selected D$ cached request is AcquireBlock/GrantData+inner E;
 // I$ and DMA requests are Get/AccessAckData and create no coherent client.
 bool inner_acquire=false;
 bool resident=false; // exact native LLC hit: no outer acquire/fill/outer E
 // Native device-path capture AFTER original coherent_access. Only a hit
 // with no private probe may retire its Get MSHR at SourceD request capture.
 bool device_resident_no_probe=false;
 std::uint64_t inner_address=0,inner_bytes=0;
 // Exact effects captured in this cache-access child walk, before any parent
 // max/probe joins. Never clone the enclosing CPU request onto each record.
 SharedEffects source_request;
};
struct ReadParentWriteback {
 // Original private-victim ReleaseData, observed before its lower read child.
 // Service remains included once in the existing residual request bound.
 std::uint64_t address=0,bytes=0,before_child=0;
 std::vector<merlin_timing::ValueId>writes;
};
struct ReadAllocationEffects {
 std::uint32_t size=sizeof(ReadAllocationEffects);
 // Residual ORIGINAL parent service, excluding per-allocation child walks.
 // It is submitted once. Its private fill/CPU destination writes publish after
 // EVERY child; separately observed parent_writebacks publish at prefix-ready.
 // Children own their lookup/lower effects and source-stage replacements.
 SharedEffects source_request;
 std::vector<ReadAllocation>allocations;
 std::vector<ReadParentWriteback>parent_writebacks;
 // SourceD registered data-read stages, not an arbitrary command surcharge.
 merlin_timing::Cycle response_stages=2;
 std::string unavailable;
};
struct ReadAllocationService {
 std::size_t size=sizeof(ReadAllocationService);
 void*opaque=nullptr;
 // false means no captured allocation: ordinary effects stay unchanged.
 // true with unavailable means refusal; NEVER fall back to decomposed costs.
 bool(*take)(void*,ReadAllocationEffects*)=nullptr;
 bool(*client_released)(void*,const VictimProbe*,merlin_timing::Cycle)=nullptr;
};
using InstallReadAllocationService=void(*)(void*,const ReadAllocationService*);
using ReadAllocationReady=void(*)(void*,merlin_timing::Cycle);
// Copies the batch and origin before returning. Completion is asynchronous;
// it must not advance/step a timeline recursively from an actor callback.
// The CPU caller retains cookie until ready or terminal timeline failure.
using SubmitReadAllocations=bool(*)(void*,const ReadAllocationEffects*,
 const merlin_timing::StageOrigin*,merlin_timing::Cycle,void*,ReadAllocationReady);
// Optional CPU request intake. The native private-cache preview is read-only:
// it supplies the original LLC line requests, never a speculative LLC lookup.
// Classification runs only after those requests own the finite source MSHRs.
struct CpuReadAdmission {
 std::size_t size=sizeof(CpuReadAdmission);
 std::vector<std::uint64_t>line_addresses;
};
enum class CpuReadLookupStatus {accepted,retry,refused};
using ClassifyCpuRead=CpuReadLookupStatus(*)(void*,merlin_timing::Cycle,ReadAllocationEffects*);
using SubmitCpuRead=bool(*)(void*,const CpuReadAdmission*,const merlin_timing::StageOrigin*,
 merlin_timing::Cycle,void*,ClassifyCpuRead,ReadAllocationReady);
}
#endif
