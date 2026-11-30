#ifndef SPIKE_TIMING_WRITE_TRANSACTION_HPP
#define SPIKE_TIMING_WRITE_TRANSACTION_HPP
#include "provider.hpp"
#include <limits>
namespace spike_timing {
// Optional typed side channel. Transaction coverage and actually modified
// bytes are different facts; no unmasked byte becomes a write dependency.
// It admits a single complete client beat with a nonempty,
// contiguous useful mask. Multibeat, sparse and zero-mask transactions refuse.
struct WriteTransaction {
 std::uint32_t size=sizeof(WriteTransaction);
 std::uint64_t address=0,transaction_bytes=0,beat_bytes=0,mask=0;
 merlin_timing::Cycle accepted=0;
};
struct WriteUsefulBytes {std::uint64_t address,bytes;};
inline std::optional<WriteUsefulBytes> one_beat_write_useful(const WriteTransaction&r){
 if(r.size!=sizeof(r)||!r.beat_bytes||r.beat_bytes>64||
    (r.beat_bytes&(r.beat_bytes-1))||r.transaction_bytes!=r.beat_bytes||
    r.address%r.beat_bytes||r.address>UINT64_MAX-(r.beat_bytes-1)||!r.mask||
    (r.beat_bytes<64&&(r.mask>>r.beat_bytes)))return {};
 std::uint64_t begin=0;while(!(r.mask&(std::uint64_t{1}<<begin)))++begin;
 auto end=begin;while(end<r.beat_bytes&&(r.mask&(std::uint64_t{1}<<end)))++end;
 if(end<64&&(r.mask>>end))return {};
 return WriteUsefulBytes{r.address+begin,end-begin};
}
// The write service optionally exposes a separate selected private-probe
// actor; its busy interval and response readiness are distinct.
struct WriteProbe {
 merlin_timing::ResourceId resource;
 merlin_timing::Cycle lookup,dirty_enter,data_pipeline,metadata;
 std::uint64_t line_bytes,beat_bytes;
 bool dirty;
};
// A cold-output miss is a real allocation event, not a pre-warmed resident
// hit. Lower service retains the selected model's prices; the source actor
// owns A/C/D transport, MSHR credit and cache publication.
struct WriteMiss {
 std::uint64_t line=0,set=0,slot=0,generation=0;
 std::optional<std::uint64_t> evicted_line;
 bool dirty_eviction=false,acquire_block=false;
 // Independent lower transactions, before source transport. Each includes
 // only the original DRAM service (never Directory/MSHR or a guessed fee).
 merlin_timing::Cycle fill_latency=0,fill_bus=0,release_latency=0,release_bus=0;
 // Dirty eviction has two distinct storage owners: old DRAM bytes complete
 // on writeback acknowledgment; new cache bytes complete on SourceD S4.
 std::vector<merlin_timing::ValueId>release_writes;
};
// Victim-rprobe snapshot. Its identity is the ORIGINAL replaced Directory
// entry, not the new allocation or a synthetic target-line probe.
struct VictimProbe {
 std::uint64_t line=0,set=0,way=0,generation=0,private_slot=0;
 bool llc_dirty=false,private_dirty=false;
 merlin_timing::Cycle client_ready=0;
 std::string source_identity;
};
struct WriteTransactionEffects {
 // Owner stops at SourceD request readiness, BEFORE S2/S3/ACK/publication.
 SharedEffects source_request;
 bool sram_read_required=false;
 std::string unavailable;
 std::optional<WriteProbe> probe;
 // Only the cold-output route allocates: a resident route leaves these empty.
 std::optional<WriteMiss> miss;
 std::optional<VictimProbe> victim;
};
struct WriteTransactionService {
 std::size_t size=sizeof(WriteTransactionService);
 void*opaque=nullptr;
 bool(*admit)(void*,const WriteTransaction*,WriteTransactionEffects*)=nullptr;
};
using InstallWriteTransactionService=void(*)(void*,const WriteTransactionService*);
// Optional full-packet side channel: ONE Directory/MSHR/probe request and ONE
// D acknowledgement, even when the original PutFull has several A beats.
// This deliberately does not admit masked, crossing-line or split packets.
struct FullWritePacket {
 std::uint32_t size=sizeof(FullWritePacket);
 std::uint64_t address=0,transaction_bytes=0,beat_bytes=0;
 merlin_timing::Cycle accepted=0;
};
inline bool full_write_packet_valid(const FullWritePacket&r){
 return r.size==sizeof(r)&&r.beat_bytes==16&&
   r.transaction_bytes>=16&&r.transaction_bytes<=64&&
   !(r.transaction_bytes&(r.transaction_bytes-1))&&
   !(r.address%r.transaction_bytes)&&r.address<=UINT64_MAX-(r.transaction_bytes-1);
}
struct FullWritePacketService {
 std::size_t size=sizeof(FullWritePacketService);
 void*opaque=nullptr;
 bool(*admit)(void*,const FullWritePacket*,WriteTransactionEffects*)=nullptr;
};
using InstallFullWritePacketService=void(*)(void*,const FullWritePacketService*);
// The cold-output write service: beats and packets with their miss, dirty
// release writes and victim probe, and the victim client's release.
struct ColdWriteService {
 std::size_t size=sizeof(ColdWriteService);
 void*opaque=nullptr;
 bool(*beat)(void*,const WriteTransaction*,WriteTransactionEffects*)=nullptr;
 bool(*packet)(void*,const FullWritePacket*,WriteTransactionEffects*)=nullptr;
 bool(*client_released)(void*,const VictimProbe*,merlin_timing::Cycle)=nullptr;
};
using InstallColdWriteService=void(*)(void*,const ColdWriteService*);
// Original PutPartial/PutFull packet. One owner/ACK covers all client beats;
// useful bytes are independently validated against every original byte mask.
struct MaskedWritePacket {
 std::uint32_t size=sizeof(MaskedWritePacket);
 std::uint64_t address=0,transaction_bytes=0,beat_bytes=16;
 std::vector<std::uint64_t>masks;
 merlin_timing::Cycle accepted=0;
};
inline std::optional<WriteUsefulBytes> masked_write_packet_useful(const MaskedWritePacket&r){
 if(r.size!=sizeof(r)||r.beat_bytes!=16||r.transaction_bytes<16||r.transaction_bytes>64||
    (r.transaction_bytes&(r.transaction_bytes-1))||r.address%r.transaction_bytes||
    r.address>UINT64_MAX-(r.transaction_bytes-1)||r.masks.size()!=r.transaction_bytes/16)return {};
 std::uint64_t first=r.transaction_bytes,last=0,count=0;
 for(std::size_t b=0;b<r.masks.size();++b){
   if(r.masks[b]>>16)return {};
   for(unsigned bit=0;bit<16;++bit)if(r.masks[b]&(1ull<<bit)){
     const auto offset=b*16+bit;first=std::min(first,std::uint64_t(offset));last=offset;++count;
   }
 }
 if(!count||last-first+1!=count)return {};
 return WriteUsefulBytes{r.address+first,count};
}
// Exact pre-mutation native Directory premise. A dirty resident Put without
// private probes needs no metadata write/acquire/GrantAck. The absence of an
// outer miss alone never implies this fact.
struct MaskedWriteEffects {
 WriteTransactionEffects original;
 bool resident_dirty_no_probe=false;
};
// The original masked packet with the native resident-dirty premise; callers
// that do not retire early use only its original effects.
struct MaskedWriteService {
 std::size_t size=sizeof(MaskedWriteService);
 void*opaque=nullptr;
 bool(*packet)(void*,const MaskedWritePacket*,MaskedWriteEffects*)=nullptr;
};
using InstallMaskedWriteService=void(*)(void*,const MaskedWriteService*);


}
#endif
