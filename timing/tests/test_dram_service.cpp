#include "memory.hpp"
#include <cassert>
#include <iostream>
#include <map>
using namespace spike_timing;
using namespace merlin_timing;
template<class T> View<T> v(const std::vector<T>&x){return {x.data(),x.size()};}
// usage: test-dram-service MODEL MODE  (MODE: selected | legacy | reject | cold | cold_reject)
int main(int argc,char**argv){
  assert(argc==3);const std::string mode(argv[2]);
  try{
    Model model(argv[1]);Engine engine(model.max_values,model.resources);
    ValueId next=0;std::map<std::string,std::uint64_t>counts;unsigned unknown=0;
    MemorySystem memory(model,engine,[&](std::size_t n){auto id=next;next+=n;return id;},
      [&](const std::string&k,std::uint64_t n){counts[k]+=n;},[&](const std::string&){++unknown;});
    if(mode=="reject")return 1;
    if(mode=="cold"||mode=="cold_reject"){
      memory.bootstrap_primary_elf("/nonexistent.elf");
      if(mode=="cold_reject")return 1;
      assert(memory.bootstrap_report().find("\"selected_gsim_loadmem\"")!=std::string::npos);
      assert(memory.bootstrap_report().find("\"resident_lines\":0")!=std::string::npos);
      assert(counts["modeled.loader_bootstrap.cold_caches"]==1&&unknown==0);
      std::cout<<"loadmem cold-cache start passed\n";return 0;
    }
    const auto read=model.resource("memory.dram.read"),write=model.resource("memory.dram.write"),shared=model.resource("memory.shared");
    auto demand=[&](const SharedEffects&x,std::optional<ResourceId>r){Cycle c=0;for(const auto&d:x.demands)if(r&&d.resource==*r)c+=d.occupancy.value_or(0);return c;};
    auto submit=[&](const SharedEffects&x){return engine.submit({0,v(x.reads),v(x.writes),v(x.demands),x.latency,true});};
    // One cold 8-byte read: l1 miss price 2, then request 5 and eight 8-byte beats.
    const auto a=memory.access({{0x1000,8,false}},"cpu_data");
    const auto b=memory.access({{0x2040,8,false}},"cpu_data");
    if(mode=="legacy"){
      // Aggregate law: 10 cycles + 0.25 cycles/byte on the shared bus.
      assert(a.latency==Cycle{2+10+16}&&demand(a,shared)==16&&!read&&!write);
      std::cout<<"legacy aggregate DRAM path unchanged\n";return 0;
    }
    assert(mode=="selected");
    assert(a.latency==Cycle{2+5+8}&&demand(a,read)==8&&demand(a,write)==0&&demand(a,shared)==0);
    assert(counts["modeled.dram.read_beats"]==16&&counts["modeled.dram_request_bytes"]==128);
    // Two independent misses overlap their request latency: the second
    // waits only for the read channel's eight beats, not the first miss.
    const auto first=submit(a),second=submit(b);
    assert(first.ready&&second.ready&&*first.ready==15&&*second.ready==*first.ready+8);
    // A dirty victim writes eight beats on the write channel, independent of
    // the fill's read beats (one line each way).
    submit(memory.access({{0x3000,8,true}},"cpu_data"));
    const auto c=memory.access({{0x3400,8,false}},"cpu_data");
    assert(counts["modeled.writeback_bytes"]==64&&counts["modeled.dram.write_beats"]==8);
    assert(demand(c,read)==8&&demand(c,write)==8&&c.latency==Cycle{2+13+13});
    assert(unknown==0&&engine.report().complete);
    std::cout<<"outer memory port: pipelined misses and separate read/write data channels\n";
  }catch(const std::invalid_argument&e){
    if(mode=="reject"||mode=="cold_reject")return 0;
    std::cerr<<e.what()<<"\n";return 1;
  }
  return 0;
}
