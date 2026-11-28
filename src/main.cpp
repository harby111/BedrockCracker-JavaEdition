// Nether Bedrock Cracker - C++14 port
// Derived from 19MisterX98/Nether_Bedrock_Cracker (LGPL-3.0).
// The nextLong reversal arithmetic is translated from next_long_reverser 0.1.0 (MIT); see NOTICE.md.
#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include "gpu_opencl.hpp"

namespace nb {
const uint64_t MASK=(1ULL<<48)-1, MULT=0x5DEECE66DULL, ADD=11ULL;
const uint64_t ROOF_HASH=343340730ULL, FLOOR_HASH=2042456806ULL;
const uint64_t CHUNK=(1ULL<<37), SPACE=(1ULL<<48);

struct Block { int32_t x,y,z; bool bedrock; };
enum class Mode { Normal, Paper };
enum class Output { World, Structure };

uint64_t nextLong(uint64_t seed) {
    uint64_t s=(seed^MULT)&MASK;
    s=(s*MULT+ADD)&MASK; uint32_t h=static_cast<uint32_t>(s>>16);
    s=(s*MULT+ADD)&MASK; uint32_t l=static_cast<uint32_t>(s>>16);
    int64_t hs=(h&0x80000000U)?static_cast<int64_t>(h)-0x100000000LL:h;
    int64_t ls=(l&0x80000000U)?static_cast<int64_t>(l)-0x100000000LL:l;
    return (static_cast<uint64_t>(hs)<<32)+static_cast<uint64_t>(ls);
}
int64_t floorDiv(int64_t x,int64_t y) {
    int64_t q=x/y, r=x%y;
    if(r && ((x<0)!=(y<0))) --q;
    return q;
}
// Translation of next_long_reverser::get_next_long; input is intentionally 48-bit.
// A reverse of Java nextLong has at most four candidates. Keep them on
// the stack: this routine is reached from the hot cross-check path.
struct SeedCandidates {
    std::array<uint64_t,4> values{};
    size_t count=0;
    void push_back(uint64_t value) { values[count++]=value; }
    uint64_t* begin() { return values.data(); }
    uint64_t* end() { return values.data()+count; }
    const uint64_t* begin() const { return values.data(); }
    const uint64_t* end() const { return values.data()+count; }
};
SeedCandidates getNextLong(uint64_t v) {
    v &= MASK;
    int64_t lo=static_cast<int64_t>(v&0xffffffffULL);
    int64_t hi=static_cast<int64_t>(v>>32);
    if(lo&0x80000000LL) ++hi;
    const int64_t danger=1;
    const int64_t lowMin=lo<<(16-danger);
    const int64_t lowMax=((lo+1)<<(16-danger))-1;
    const int64_t upperMin=((hi<<16)-107048004364969LL)>>danger;
    const int64_t m1base=floorDiv(lowMax*(-33441LL)+upperMin*17549LL,1LL<<(31-danger))+1;
    const int64_t m2base=floorDiv(lowMin*46603LL+upperMin*39761LL,1LL<<(32-danger))+1;
    SeedCandidates out;
    for(int i=0;i<2;i++) for(int j=0;j<2;j++) {
        const int64_t m1=m1base+i, m2=m2base+j;
        const int64_t seed=-39761LL*m1+35098LL*m2;
        if(((46603LL*m1+66882LL*m2+107048004364969LL)>>16)==hi &&
           (static_cast<uint64_t>(seed)>>16)==static_cast<uint64_t>(lo))
            out.push_back((static_cast<uint64_t>(seed)*254681119335897ULL+120305458776662ULL)&MASK);
    }
    return out;
}
SeedCandidates reverseNextLong(uint64_t v) {
    auto r=getNextLong(v); for(auto& x:r) x^=MULT; return r;
}
uint64_t posHash(int32_t x,int32_t y,int32_t z) {
    uint32_t wx=static_cast<uint32_t>(x)*3129871U;
    int64_t sx=(wx&0x80000000U)?static_cast<int64_t>(wx)-0x100000000LL:wx;
    uint64_t p=static_cast<uint64_t>(sx^(static_cast<int64_t>(z)*116129781LL)^static_cast<int64_t>(y));
    return (p*p*42317861ULL+p*11ULL)>>16;
}
struct Check {
    uint64_t hash=0, condition=0, offset=0;
    Check()=default;
    Check(uint64_t h,uint64_t l,uint64_t u,uint64_t lm) {
        offset=MASK-u; hash=h&(MASK-lm); condition=l+offset-lm*MULT;
    }
    bool test(uint64_t upper) const {
        return ((((upper^hash)*MULT)+offset)&MASK)<condition;
    }
};
struct Filter {
    uint64_t hash, lower, upper, possible=MASK;
    Filter(const Block& b,Mode mode) {
        lower=0; upper=MASK;
        if(b.y>5) {
            double q=static_cast<double>(5-(b.y-122))/5.0;
            if(b.bedrock) lower=static_cast<uint64_t>(q*static_cast<double>(MASK));
            else upper=static_cast<uint64_t>(q*static_cast<double>(MASK));
        } else {
            double q=static_cast<double>(5-b.y)/5.0;
            if(b.bedrock) upper=static_cast<uint64_t>(q*static_cast<double>(MASK));
            else lower=static_cast<uint64_t>(q*static_cast<double>(MASK));
        }
        int32_t hy=(mode==Mode::Paper)?(b.y>5?122:0):b.y;
        hash=posHash(b.x,hy,b.z)^MULT;
    }
    uint64_t bound() const { return upper-lower; }
    double discard(unsigned bits) const {
        uint64_t lm=(1ULL<<bits)-1, b=bound()+lm*MULT;
        double chance=static_cast<double>(b)/static_cast<double>(possible);
        return std::max(0.0,1.0-chance)*static_cast<double>(1ULL<<bits);
    }
    Check make(unsigned bits) {
        uint64_t lm=(1ULL<<bits)-1, range=lm*MULT+bound();
        if(range>=possible) throw std::runtime_error("Internal filter range overflow");
        possible=range; return Check(hash,lower,upper,lm);
    }
};
uint64_t filterPower(const std::vector<Filter>& f) {
    double n=1.0; for(const auto& x:f) n*=1.0-x.discard(0);
    n*=static_cast<double>(SPACE);
    return n<=0?0:static_cast<uint64_t>(n);
}
uint64_t estimateResultAmount(const std::vector<Block>& blocks,Mode mode) {
    std::vector<Filter> filters;
    filters.reserve(blocks.size());
    for(const auto& block:blocks) filters.emplace_back(block,mode);
    return filterPower(filters);
}
std::string formatCount(uint64_t value) {
    std::string result=std::to_string(value);
    for(int pos=static_cast<int>(result.size())-3;pos>0;pos-=3)
        result.insert(static_cast<size_t>(pos),",");
    return result;
}
std::string formatEstimate(uint64_t value) {
    return value==0 ? "<1 (rounded down)" : formatCount(value);
}
const uint64_t LARGE_RESULT_WARNING=1000000000ULL;
struct Cross {
    std::vector<Check> secondary;
    uint64_t primaryHash=0,secondaryHash=0;
    Output output=Output::World;
    bool accepts(uint64_t s) const { for(const auto& c:secondary) if(c.test(s)) return false; return true; }
    template<typename Emit>
    void run(uint64_t s,const Emit& emit,const std::atomic<bool>& stop) const {
        for(uint64_t a:reverseNextLong(s)) {
            if(stop.load(std::memory_order_relaxed)) return;
            uint64_t common=a^primaryHash;
            if(!accepts(nextLong(common^secondaryHash))) continue;
            for(uint64_t structure:reverseNextLong(common)) {
                if(stop.load(std::memory_order_relaxed)) return;
                if(output==Output::Structure) emit(structure);
                else for(uint64_t prev:reverseNextLong(structure)) {
                    if(stop.load(std::memory_order_relaxed)) return;
                    emit(nextLong(prev));
                }
            }
        }
    }
};
struct Layer { std::vector<std::array<Check,8>> groups; };
struct Plan {
    std::array<Layer,13> layer;
    Cross cross;
    template<typename Emit>
    void run(size_t idx,uint64_t upper,const Emit& emit,const std::atomic<bool>& stop) const {
        // The outer worker calls run(0, ...) once per 4096-leaf batch and
        // checks stop again before starting the next batch. Avoid a sequentially
        // consistent atomic load at every recursive node.
        if(idx==0 && stop.load(std::memory_order_relaxed)) return;
        for(const auto& g:layer[idx].groups) for(const auto& c:g) if(c.test(upper)) return;
        if(idx==12) { cross.run(upper,emit,stop); return; }
        uint64_t split=1ULL<<(11-idx);
        run(idx+1,upper,emit,stop);
        run(idx+1,upper+split,emit,stop);
    }
    // Reference traversal used by the optional CPU/GPU parity self-test.
    void collectPrimary(size_t idx,uint64_t upper,std::vector<uint64_t>& out) const {
        for(const auto& g:layer[idx].groups)
            for(const auto& check:g)
                if(check.test(upper)) return;
        if(idx==12) { out.push_back(upper); return; }
        const uint64_t split=1ULL<<(11-idx);
        collectPrimary(idx+1,upper,out);
        collectPrimary(idx+1,upper+split,out);
    }
};
Plan makePlan(const std::vector<Block>& blocks,Mode mode,Output output) {
    std::vector<Filter> floor,roof;
    for(const auto& b:blocks) (b.y<64?floor:roof).emplace_back(b,mode);
    bool floorPrimary=filterPower(floor)<filterPower(roof);
    std::vector<Filter> primary=floorPrimary?floor:roof, secondary=floorPrimary?roof:floor;
    Plan p;
    for(unsigned bits=12;;--bits) {
        std::vector<size_t> order;
        for(size_t i=0;i<primary.size();++i) if(primary[i].discard(bits)>0) order.push_back(i);
        // Test the filters with the highest estimated rejection rate first.
        // This only changes evaluation order; every valid filter is still tested.
        std::sort(order.begin(),order.end(),[&](size_t a,size_t b){return primary[a].discard(bits)>primary[b].discard(bits);});
        std::vector<Check> checks; for(size_t i:order) checks.push_back(primary[i].make(bits));
        Layer& dst=p.layer[12-bits];
        for(size_t i=0;i<checks.size();i+=8) {
            std::array<Check,8> g{};
            for(size_t j=0;j<8&&i+j<checks.size();++j) g[j]=checks[i+j];
            dst.groups.push_back(g);
        }
        if(bits==0) break;
    }
    for(auto& f:secondary) p.cross.secondary.push_back(f.make(0));
    p.cross.primaryHash=floorPrimary?FLOOR_HASH:ROOF_HASH;
    p.cross.secondaryHash=floorPrimary?ROOF_HASH:FLOOR_HASH;
    p.cross.output=output;
    return p;
}
std::vector<Check> flatChecks(const std::vector<Block>& b,bool roof,Mode mode) {
    std::vector<Check> r;
    for(const auto& x:b) if((x.y>5)==roof) { Filter f(x,mode); r.push_back(f.make(0)); }
    return r;
}
bool allPass(const std::vector<Check>& c,uint64_t seed) {
    for(const auto& x:c) if(x.test(seed)) return false; return true;
}
std::vector<Block> loadBlocks(const std::string& path) {
    std::ifstream in(path); if(!in) throw std::runtime_error("Cannot open block file: "+path);
    std::vector<Block> out; std::string line; size_t no=0;
    while(std::getline(in,line)) {
        ++no; auto first=line.find_first_not_of(" \t\r");
        if(first==std::string::npos||line[first]=='#') continue;
        std::istringstream s(line); long long x,y,z; std::string type;
        if(!(s>>x>>y>>z)) throw std::runtime_error("Invalid coordinates at line "+std::to_string(no));
        if(x< -30000000LL||x>30000000LL||z< -30000000LL||z>30000000LL)
            throw std::runtime_error("X/Z outside Minecraft limits at line "+std::to_string(no));
        if(!((y>=1&&y<=4)||(y>=123&&y<=126))) throw std::runtime_error("Y must be 1..4 or 123..126 at line "+std::to_string(no));
        bool bedrock=true;
        if(s>>type) {
            for(char& c:type) c=static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if(type=="other") bedrock=false; else if(type!="bedrock") throw std::runtime_error("Type must be Bedrock or Other at line "+std::to_string(no));
        }
        out.push_back({static_cast<int32_t>(x),static_cast<int32_t>(y),static_cast<int32_t>(z),bedrock});
        if(out.size()>200) throw std::runtime_error("Maximum 200 block rows");
    }
    if(out.empty()) throw std::runtime_error("No block positions in input file");
    return out;
}
uint64_t parseSeed(const std::string& s) {
    if(s.empty()) throw std::runtime_error("Empty seed");
    return s[0]=='-'?static_cast<uint64_t>(std::stoll(s)):static_cast<uint64_t>(std::stoull(s));
}
std::vector<uint64_t> loadSeeds(const std::string& path) {
    std::ifstream in(path); if(!in) throw std::runtime_error("Cannot open seed list: "+path);
    std::vector<uint64_t> r; std::string line; size_t no=0;
    while(std::getline(in,line)) {
        ++no; auto f=line.find_first_not_of(" \t\r"); if(f==std::string::npos||line[f]=='#') continue;
        std::istringstream s(line); std::string v; s>>v;
        try { r.push_back(parseSeed(v)); } catch(...) { throw std::runtime_error("Invalid seed at line "+std::to_string(no)); }
    }
    return r;
}
std::string signedSeed(uint64_t v) {
    if(v<=static_cast<uint64_t>(INT64_MAX)) return std::to_string(static_cast<int64_t>(v));
    return "-"+std::to_string((~v)+1ULL);
}
bool selfTest() {
    const uint64_t world=765906787396911863ULL, roofSeed=191924403737289ULL, floorSeed=18240473916414ULL;
    uint64_t r=nextLong(world);
    if((nextLong(r^ROOF_HASH)&MASK)!=roofSeed || (nextLong(r^FLOOR_HASH)&MASK)!=floorSeed) return false;
    bool reverseOk=false;
    for(uint64_t x:reverseNextLong(nextLong(123ULL)&MASK)) if(x==123ULL) reverseOk=true;
    if(!reverseOk) return false;
    const Block b[]={
      {18,123,-117,false},{18,123,-118,false},{18,123,-119,false},{33,126,-99,false},{35,126,-99,false},{38,126,-99,false},
      {19,123,-117,true},{19,123,-118,true},{19,123,-119,true},{25,126,-112,true},{25,126,-113,true},{25,126,-114,true},
      {11,1,-111,false},{11,1,-110,false},{11,1,-109,false},{14,4,-97,false},{14,4,-96,false},{14,4,-94,false},
      {10,1,-111,true},{10,1,-110,true},{10,1,-109,true},{11,4,-97,true},{11,4,-96,true},{11,4,-94,true}
    };
    std::vector<Block> blocks(b,b+24); Plan p=makePlan(blocks,Mode::Normal,Output::World);
    std::atomic<bool> stop(false); bool found=false;
    auto emit=[&](uint64_t x){if(x==world) found=true;};
    const uint64_t knownGroup=roofSeed&0xFFFFFFFFF000ULL;
    p.run(0,knownGroup,emit,stop);
    if(!found) return false;

    // When an OpenCL device is present, exercise the GPU tree against the
    // same known fixture. Lack of an OpenCL runtime is not a CPU self-test failure.
    std::vector<std::vector<GpuCheck>> gpuLayers(13);
    for(size_t level=0;level<13;++level)
        for(const auto& group:p.layer[level].groups)
            for(const Check& check:group)
                gpuLayers[level].push_back(GpuCheck{check.hash,check.condition,check.offset});
    GpuFilter gpu;
    std::string gpuError;
    if(gpu.initialize(gpuLayers,1U<<16,gpuError)) {
        std::vector<uint64_t> expected, candidates;
        p.collectPrimary(0,knownGroup,expected);
        if(!gpu.process(knownGroup,1,candidates,gpuError)) return false;
        std::sort(expected.begin(),expected.end());
        std::sort(candidates.begin(),candidates.end());
        if(candidates!=expected) return false;
        bool gpuFound=false;
        auto gpuEmit=[&](uint64_t x){if(x==world) gpuFound=true;};
        for(uint64_t candidate:candidates) p.cross.run(candidate,gpuEmit,stop);
        if(!gpuFound) return false;
    }
    return true;
}
struct Options {
    std::string blocks,seeds,save;
    unsigned threads=0; uint64_t maxResults=0;
    Mode mode=Mode::Normal; Output output=Output::World;
    bool estimateOnly=false, assumeYes=false, useGpu=false;
};
void usage() {
    std::cout<<"Nether Bedrock Cracker C++14\n"
      <<"Usage: BedrockCracker.exe --blocks positions.txt [options]\n"
      <<" --threads N             Worker count (default: detected CPU count)\n"
      <<" --mode normal|paper     Vanilla or old PaperMC generation\n"
      <<" --output world|structure  Output world or structure seeds\n"
      <<" --seed-list FILE        Filter a provided seed list only\n"
      <<" --save FILE             Save matches to a text file\n"
      <<" --max-results N         Stop after N matches; 0 means no limit\n"
      <<" --estimate              Show estimated candidate count and exit\n"
      <<" --yes                   Skip the large-search confirmation prompt\n"
      <<" --gpu                   Enable experimental OpenCL GPU filtering (full scans only)\n"
      <<" --self-test             Run verification tests\n --help                  Show this help\n"
      <<"Block rows: X Y Z [Bedrock|Other]; Y=1..4 or 123..126.\n";
}
Options args(int argc,char** argv) {
    Options o;
    for(int i=1;i<argc;i++) {
        std::string a=argv[i];
        auto value=[&](){if(i+1>=argc) throw std::runtime_error("Missing value for "+a); return std::string(argv[++i]);};
        if(a=="--blocks") o.blocks=value(); else if(a=="--seed-list") o.seeds=value();
        else if(a=="--save") o.save=value(); else if(a=="--threads") o.threads=static_cast<unsigned>(std::stoul(value()));
        else if(a=="--max-results") o.maxResults=std::stoull(value());
        else if(a=="--estimate") o.estimateOnly=true;
        else if(a=="--yes") o.assumeYes=true;
        else if(a=="--gpu") o.useGpu=true;
        else if(a=="--mode") {std::string v=value(); if(v=="paper") o.mode=Mode::Paper; else if(v!="normal") throw std::runtime_error("Unknown mode: "+v);}
        else if(a=="--output") {std::string v=value(); if(v=="structure") o.output=Output::Structure; else if(v!="world") throw std::runtime_error("Unknown output: "+v);}
        else if(a=="--self-test") o.blocks="__SELF_TEST__";
        else if(a=="--help"||a=="-h") {usage(); std::exit(0);}
        else throw std::runtime_error("Unknown argument: "+a);
    }
    return o;
}
int run(const Options& o) {
    auto blocks=loadBlocks(o.blocks);
    const uint64_t estimate=estimateResultAmount(blocks,o.mode);
    if(o.estimateOnly) {
        std::cout<<"Naive estimated candidates for a full 48-bit search: "<<formatEstimate(estimate)<<"\n";
        std::cout<<"This is an approximation, not a guaranteed number of final world seeds.\n";
        if(estimate>=LARGE_RESULT_WARNING)
            std::cout<<"WARNING: this estimate is over one billion. A full scan may take a very long time and produce a very large results file.\n";
        return 0;
    }
    auto seeds=o.seeds.empty()?std::vector<uint64_t>():loadSeeds(o.seeds);
    if(!o.seeds.empty()&&seeds.empty()) throw std::runtime_error("Seed list is empty; refusing to run a full scan");
    if(seeds.empty()) {
        std::cout<<"Naive estimated candidates: "<<formatEstimate(estimate)<<"\n";
        std::cout<<"The estimate is approximate; the actual result count can differ.\n";
        if(estimate>=LARGE_RESULT_WARNING) {
            std::cout<<"WARNING: this may produce billions of candidate results and take a very long time.\n";
            if(!o.assumeYes) {
                std::cout<<"Continue with the full 48-bit search? [y/N]: ";
                std::string answer;
                std::getline(std::cin,answer);
                if(answer!="y" && answer!="Y" && answer!="yes" && answer!="YES") {
                    std::cout<<"Search cancelled. Use --estimate to inspect the estimate, or add more block positions.\n";
                    return 0;
                }
            }
        }
    } else {
        std::cout<<"Seed-list mode: checking "<<formatCount(static_cast<uint64_t>(seeds.size()))<<" supplied seeds; no full 48-bit scan will run.\n";
    }
    unsigned n=o.threads?o.threads:std::thread::hardware_concurrency(); if(!n)n=1;
    if(n>4096) throw std::runtime_error("Thread count must be at most 4096");
    std::ofstream file; if(!o.save.empty()){file.open(o.save.c_str());if(!file)throw std::runtime_error("Cannot create output: "+o.save);}
    std::mutex m; std::atomic<bool> stop(false); std::atomic<uint64_t> found(0),done(0);
    auto emit=[&](uint64_t s) {
        uint64_t k=++found; if(o.maxResults&&k>o.maxResults){stop.store(true,std::memory_order_relaxed);return;}
        std::lock_guard<std::mutex> lock(m);
        if(file) file<<signedSeed(s)<<"\n"; else if(k<=1000) std::cout<<"Seed: "<<signedSeed(s)<<"\n";
        if(o.maxResults&&k==o.maxResults) {stop.store(true,std::memory_order_relaxed);std::cout<<"Reached result limit.\n";}
    };
    if(!seeds.empty()) {
        auto roof=flatChecks(blocks,true,o.mode), floor=flatChecks(blocks,false,o.mode);
        for(uint64_t s:seeds) {
            if(stop) break; uint64_t rand=nextLong(s);
            if(allPass(roof,nextLong(rand^ROOF_HASH)&MASK)&&allPass(floor,nextLong(rand^FLOOR_HASH)&MASK)) emit(s);
        }
        std::cout<<"Checked "<<seeds.size()<<" supplied seeds.\n";
        if(o.useGpu) std::cout<<"GPU acceleration applies only to full 48-bit scans; seed-list mode was checked on the CPU.\n";
    } else {
        Plan p=makePlan(blocks,o.mode,o.output);
        bool gpuReady=false;
        GpuFilter gpu;
        if(o.useGpu) {
            std::vector<std::vector<GpuCheck>> gpuLayers(13);
            for(size_t level=0;level<13;++level) {
                for(const auto& group:p.layer[level].groups) {
                    for(const Check& check:group)
                        gpuLayers[level].push_back(GpuCheck{check.hash,check.condition,check.offset});
                }
            }
            std::string gpuError;
            gpuReady=gpu.initialize(gpuLayers,1U<<20,gpuError);
            if(gpuReady) std::cout<<"OpenCL GPU enabled: "<<gpu.deviceName()<<" (hybrid dynamic scheduling).\n";
            else std::cout<<"OpenCL GPU unavailable: "<<gpuError<<". Continuing with CPU only.\n";
        }

        std::cout<<"Scanning 48-bit seed space using "<<n<<" CPU threads";
        if(gpuReady) std::cout<<" + 1 GPU worker";
        std::cout<<".\n";

        auto reportProgress=[&](uint64_t amount) {
            const uint64_t progress=done.fetch_add(amount,std::memory_order_relaxed)+amount;
            if(!stop.load(std::memory_order_relaxed)) {
                std::lock_guard<std::mutex> lock(m);
                std::cout<<"\rProgress "<<std::fixed<<std::setprecision(4)
                         <<(100.0*static_cast<double>(progress)/static_cast<double>(SPACE))
                         <<"% | results "<<found.load()<<std::flush;
            }
        };

        if(gpuReady) {
            // Each work item on the GPU follows the same 13-level filter tree
            // as one p.run(0, base) call on the CPU. Ranges are claimed atomically,
            // so no seed-space interval is searched twice or left unassigned.
            const uint64_t totalGroups=SPACE>>12;
            const uint64_t cpuBatchGroups=1ULL<<25;
            // Match GpuFilter::kMaxGroupsPerBatch (1<<18) to avoid unconditional CPU fallback.
            const uint32_t gpuBatchGroups=1U<<18;
            std::atomic<uint64_t> nextGroup(0);
            std::vector<std::thread> workers;
            workers.reserve(n);

            std::thread gpuWorker([&]() {
                bool gpuHealthy=true;
                std::vector<uint64_t> candidates;
                while(!stop.load(std::memory_order_relaxed)) {
                    const uint64_t begin=nextGroup.fetch_add(gpuBatchGroups,std::memory_order_relaxed);
                    if(begin>=totalGroups) break;
                    const uint64_t end=std::min<uint64_t>(begin+gpuBatchGroups,totalGroups);
                    const uint32_t count=static_cast<uint32_t>(end-begin);
                    bool completed=false;
                    if(gpuHealthy) {
                        std::string gpuError;
                        completed=gpu.process(begin<<12,count,candidates,gpuError);
                        if(!completed) {
                            gpuHealthy=false;
                            std::lock_guard<std::mutex> lock(m);
                            std::cout<<"\nGPU batch fallback: "<<gpuError<<". Remaining GPU-assigned work will be checked by the CPU.\n";
                        }
                    }
                    if(completed) {
                        for(uint64_t candidate:candidates) {
                            if(stop.load(std::memory_order_relaxed)) break;
                            p.cross.run(candidate,emit,stop);
                        }
                    } else {
                        // Fail closed: if the device is absent, reports an error, or
                        // its bounded candidate list overflows, redo the entire batch
                        // with the reference CPU tree. No partial GPU output is trusted.
                        for(uint64_t group=begin;group<end&&!stop.load(std::memory_order_relaxed);++group)
                            p.run(0,group<<12,emit,stop);
                    }
                    reportProgress((end-begin)<<12);
                }
            });

            for(unsigned t=0;t<n;++t) {
                workers.emplace_back([&]() {
                    while(!stop.load(std::memory_order_relaxed)) {
                        const uint64_t begin=nextGroup.fetch_add(cpuBatchGroups,std::memory_order_relaxed);
                        if(begin>=totalGroups) break;
                        const uint64_t end=std::min<uint64_t>(begin+cpuBatchGroups,totalGroups);
                        for(uint64_t group=begin;group<end&&!stop.load(std::memory_order_relaxed);++group)
                            p.run(0,group<<12,emit,stop);
                        reportProgress((end-begin)<<12);
                    }
                });
            }
            for(auto& worker:workers) worker.join();
            gpuWorker.join();
        } else {
            // Original CPU-only scheduler remains the fallback and reference path.
            std::vector<std::thread> workers;
            for(unsigned t=0;t<n;t++) {
                uint64_t begin=((static_cast<uint64_t>(t)*(1ULL<<36))/n)<<12;
                uint64_t end=((static_cast<uint64_t>(t+1)*(1ULL<<36))/n)<<12;
                workers.emplace_back([&,begin,end](){
                    for(uint64_t cur=begin;cur<end&&!stop.load(std::memory_order_relaxed);) {
                        uint64_t last=std::min(cur+CHUNK,end);
                        for(uint64_t x=cur;x<last&&!stop.load(std::memory_order_relaxed);x+=(1ULL<<12))
                            p.run(0,x,emit,stop);
                        reportProgress(last-cur);
                        cur=last;
                    }
                });
            }
            for(auto& t:workers)t.join();
        }
        std::cout<<"\n";
    }
    if(file) file.flush();
    std::cout<<"Results found: "<<found.load()<<"\n";
    if(!o.save.empty()) std::cout<<"Saved to: "<<o.save<<"\n";
    return 0;
}
} // namespace nb

int main(int argc,char** argv) {
    try {
        nb::Options o=nb::args(argc,argv);
        if(o.blocks=="__SELF_TEST__") {if(nb::selfTest()){std::cout<<"Self-test passed.\n";return 0;} std::cerr<<"Self-test failed.\n";return 2;}
        if(o.blocks.empty()){nb::usage();return 1;}
        return nb::run(o);
    } catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<"\n";return 1;}
}
