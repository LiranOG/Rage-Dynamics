#include "common.hpp"
#include "core/ffb/pipeline.hpp"
#include "cpu.hpp"
#include <cstdlib>
#include <new>
#include <algorithm>
#include <random>

namespace {
std::atomic<Id> allocations{};
}
void* operator new(std::size_t n) {
    ++allocations;
    if(auto* p=std::malloc(n?n:1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) { return ::operator new(n); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }
void operator delete[](void* p,std::size_t) noexcept { std::free(p); }

namespace {
constexpr Signals healthy{true,true,true,false,false,true};
struct Fixture {
    Id epoch;
    InputFrame in{};
    TelemetryFrame telFrame{};
    AdapterCapabilities caps{};
    Header header(Source src,Id n,Ns now) const {
        return {schema,src,epoch,n,now,now,33,21,0,Frame::vehicle,Sign::left};
    }
    void input(Ns now,double a=.01,double v=0) {
        in={header(Source::input,in.header.seq+1,now),a/3,a,v,0,.5,0,std::nullopt,true};
    }
    void telemetry(Ns now) {
        auto& t=telFrame;
        t.header=header(Source::telemetry,++t.physicsSeq,now);
        t.capabilityRevision=5; t.adapter=9; t.build=77; t.layout=caps.layout;
        t.nativePeriod=period; t.stepSeconds=double(period)/1e9; t.present=t.valid=bench;
        auto set=[&](unsigned n,Payload p,Ns at) {
            t.fields[n-1][0]={p,at,Quality::verified,Provenance::SYNTHETIC,31};
        };
        set(1,in.rimRad,in.header.sampled); set(2,in.velocity,in.header.sampled);
        set(3,6.,now); set(42,now,now); set(45,true,now);
    }
    explicit Fixture(Id e,Ns t):epoch(e) {
        caps.version=schema; caps.revision=5; caps.adapter=9; caps.build=77;
        caps.provenance=Provenance::SYNTHETIC; caps.layout=Layout::fourFrontSteer;
        caps.frame=Frame::vehicle; caps.sign=Sign::left; caps.supported=bench; caps.valid=true;
        for(unsigned i=0;i<fieldCount;++i) if(bench & tel(i+1)) {
            caps.units[i]=registry[i].unit; caps.semantics[i]=i+1;
        }
        input(t); telemetry(t);
    }
};
void replay() {
    Config cfg;
    for(int i=0;i<16;++i) {
        Fixture f(1,second);
        Producer p(cfg.session,cfg.solver,{});
        VERIFY(p.arm(1,second,healthy,f.caps,f.in,f.telFrame));
        auto a=p.accept(second+ms,healthy,{true,true},f.in,f.telFrame);
        VERIFY(a && a->until==second+21*ms);
        f.input(second+8*ms);
        auto b=p.accept(second+8*ms,healthy,{false,true},f.in,f.telFrame);
        VERIFY(b && b->until==second+3*period && b->recorded==second && b->telemetry==1);
        f.input(second+10*ms); f.telemetry(second+10*ms);
        auto s=healthy;
        Ns now=second+10*ms;
        switch(i) {
        case 0: f.telFrame.fields[0][0].value=.2; break;
        case 1: s.emergency=true; break;
        case 2: s.focused=false; break;
        case 3: s.paused=true; break;
        case 4: s.owner=false; break;
        case 5: s.connected=false; break;
        case 6: now=b->until; break;
        case 7: now=second; break;
        case 8: f.in.header.seq=UINT64_MAX; break;
        case 9: f.in.header.epoch=2; break;
        case 10: f.in.velocity=std::nan(""); break;
        case 11: f.telFrame.header.config=22; break;
        case 12: f.telFrame.fields[2][0].sampled=second-30*ms; break;
        case 13: f.in.velocity=3; f.telemetry(now); break;
        case 14: f.in.rimRad=.59; f.telemetry(now); break; // slew
        default: f.telFrame.stepSeconds=.3;
        }
        VERIFY(!p.accept(now,s,{},f.in,f.telFrame) && p.frame().mode==Mode::fault);
        VERIFY(p.frame().requestedZero && !p.frame().lease.command);
        VERIFY(!p.accept(second+40*ms,healthy,{},f.in,f.telFrame));
        std::cout<<"REJECT,"<<i<<','<<unsigned(p.frame().fault)<<'\n';
    }
    // Seeded independent minimum with repeated input and telemetry, no interpolation.
    std::mt19937 rng(33013);
    for(int pass=0;pass<20;++pass) {
        Fixture f(1,second); Producer p(cfg.session,cfg.solver,{});
        VERIFY(p.arm(1,second,healthy,f.caps,f.in,f.telFrame));
        Ns now=second;
        for(unsigned i=0;i<500;++i) {
            now+=ms+rng()%ms;
            Hold h{now-f.in.header.sampled<2*ms,now-f.telFrame.header.sampled<period};
            if(!h.input) f.input(now);
            if(!h.telemetry) f.telemetry(now);
            auto a=p.accept(now,healthy,h,f.in,f.telFrame);
            VERIFY(a && a->until==std::min(now+20*ms,f.telFrame.header.sampled+3*period));
            VERIFY(a->id==i+1 && a->sampled==f.in.header.sampled && a->recorded==f.telFrame.header.sampled);
        }
    }
    std::cout<<"REPLAY,10000\n";
}
void pipelineLifecycle(const Config& cfg) {
    for (unsigned i=0;i<8;++i) {
        Pipeline pipe(cfg.session,cfg.solver,{});
        Fixture f(1,stamp());
        Faults faults{};
        faults.stuck=i==1; faults.dead=i==2; faults.failedRelease=i==3;
        faults.transportDelay=i==4?40*ms:0;
        faults.watchDelay=i==5?60*ms:0;
        VERIFY(pipe.begin(1,healthy,f.caps,f.in,f.telFrame,faults));
        f.input(stamp()); f.telemetry(f.in.header.sampled);
        VERIFY(pipe.step(healthy,{},f.in,f.telFrame));
        if (i==4) pipe.reload(cfg.session,cfg.solver);
        else {
            auto limit=Clock::now()+std::chrono::milliseconds(100);
            while(!pipe.committed() && pipe.active() && Clock::now()<limit)
                waitFor(ms);
            VERIFY(pipe.committed());
            if(i==5) waitFor(40*ms);
            if(i==6 || i==7) {
                if(i==6) f.in.velocity+=.1;
                Signals signals=healthy; signals.paused=i==7;
                VERIFY(!pipe.step(signals,{true,true},f.in,f.telFrame));
            }
        }
        const auto* r=pipe.finish();
        VERIFY(r && !pipe.active() && r->count==(i==4?0u:1u));
        VERIFY(!pipe.step(healthy,{true,true},f.in,f.telFrame));
        if(i==2 || i==5) VERIFY(r->expired && r->confirmed() && !r->finalValue);
        if(i==1) VERIFY(!r->confirmed() && r->finalValue!=0);
        std::cout<<"LIFE,"<<i<<','<<r->epoch<<','<<r->count<<','<<r->requested<<','<<r->expired<<','
                 <<r->ack.at<<','<<r->ack.command<<','<<r->confirmed()<<','<<int(r->life)<<'\n';
        VERIFY(!pipe.begin(1,healthy,f.caps,f.in,f.telFrame));
        waitFor(ms);
        Fixture fresh(2,stamp());
        const bool ok=pipe.begin(2,healthy,fresh.caps,fresh.in,fresh.telFrame);
        VERIFY(ok==(i!=1 && i!=3 && i!=4));
        if(ok) VERIFY(pipe.finish()->confirmed());
    }
}
void benchmark(const Config& cfg,unsigned rate,int trial) {
    Fixture f(1,stamp());
    Pipeline pipe(cfg.session,cfg.solver,ModelV1{.08,2,0,rate});
    VERIFY(pipe.begin(1,healthy,f.caps,f.in,f.telFrame));
    const auto begin=Clock::now();
    const Ns start=stamp(), cpu=threadNs();
    Ns inputAt=start, telAt=start, worst=0;
    unsigned misses=0, accepted=0;
    std::array<Ns,100> calls{},latencies{};
    const auto before=allocations.load();
    for(unsigned i=0;i<100;++i) {
        const auto target=begin+std::chrono::nanoseconds((i+1)*(second/rate));
        waitUntil(target);
        const auto now=stamp();
        const auto lag=Ns(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-target).count());
        worst=std::max(lag,worst);
        misses+=lag>=second/rate;
        Hold h{now<inputAt,now<telAt};
        if(!h.input) { f.input(now); inputAt+=((now-inputAt)/(2*ms)+1)*(2*ms); }
        if(!h.telemetry) { f.telemetry(now); telAt+=((now-telAt)/period+1)*period; }
        if (pipe.active()) {
            const auto at=stamp();
            if(pipe.step(healthy,h,f.in,f.telFrame)) calls[accepted++]=stamp()-at;
        }
    }
    const auto allocs=allocations.load()-before;
    const auto elapsed=stamp()-start, producerCpu=threadNs()-cpu;
    const bool fault=!pipe.active();
    const auto& r=*pipe.finish();
    VERIFY(r.confirmed() && !r.finalValue);
    for(unsigned i=0;i<r.count;++i) {
        const auto& e=r.events[i]; const auto& p=e.p;
        VERIFY(p.id==i+1 && p.until==std::min(p.issued+20*ms,p.recorded+3*period));
        VERIFY(p.issued<=e.published && e.published<=e.dispatched && e.dispatched<=e.applied &&
               e.applied<e.expiry && e.expiry+guard<=p.until);
        latencies[i]=e.applied-p.issued;
        std::cout<<"EVENT,"<<rate<<','<<trial<<','<<p.epoch<<','<<p.id<<','<<p.input<<','<<p.telemetry<<','
                 <<p.sampled<<','<<p.recorded<<','<<p.issued<<','<<p.until<<','<<e.published<<','
                 <<e.dispatched<<','<<e.applied<<','<<e.expiry<<','<<e.observed<<','<<p.value<<'\n';
    }
    VERIFY(r.count && accepted);
    std::sort(calls.begin(),calls.begin()+accepted);
    std::sort(latencies.begin(),latencies.begin()+r.count);
    std::cout<<"BENCH,"<<rate<<','<<trial<<','<<elapsed<<','<<accepted<<','<<r.count<<','<<worst<<','<<misses
             <<','<<fault<<','<<allocs<<','<<r.maxCommit<<','<<r.requested<<','<<r.ack.at<<','<<r.ack.command
             <<','<<producerCpu<<','<<r.cpuNs[0]<<','<<r.cpuNs[1]<<','<<r.cpuNs[2];
    for(unsigned k:{50u,95u,99u,100u})
        std::cout<<','<<calls[(k*accepted-1)/100]<<','<<latencies[(k*r.count-1)/100];
    std::cout<<'\n';
    VERIFY(allocs==0);
}
}
// PUB-F04 regression check: waits must not round up to a coarse OS timer tick (15.625 ms on Windows Server).
// The median lateness of short waits must stay far below one such tick on every supported host.
void waits() {
    VERIFY(preciseWaitAvailable());
    for (const Ns request:{Ns(250'000),ms}) {
        std::array<Ns,200> late{};
        for (auto& l:late) {
            const auto target=Clock::now()+std::chrono::nanoseconds(request);
            waitUntil(target);
            const auto now=Clock::now();
            VERIFY(now>=target);
            l=Ns(std::chrono::duration_cast<std::chrono::nanoseconds>(now-target).count());
        }
        std::sort(late.begin(),late.end());
        std::cout<<"WAIT,"<<request<<','<<late[late.size()/2]<<','<<late[late.size()*9/10]<<','<<late.back()<<'\n';
        VERIFY(late[late.size()/2]<2*ms);
    }
}
int main(int argc,char** argv) try {
    VERIFY(argc==2);
    if(std::string_view(argv[1])=="replay03") replay();
    else if(std::string_view(argv[1])=="waits") waits();
    else if(std::string_view(argv[1])=="pipeline") {
        Config cfg;
        pipelineLifecycle(cfg);
        for(auto hz:{250u,500u,1000u}) for(int trial=0;trial<2;++trial) benchmark(cfg,hz,trial);
    } else return 2;
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }

