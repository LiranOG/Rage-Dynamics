#include "common.hpp"
#include "core/ffb/output.hpp"
#include <random>
#include <ctime>
namespace {
Packet packet(Ns t, Id n=1) { return {1,n,n,n,t,t,t,t+20*ms,.01}; }
void deterministic() {
    constexpr Ns t=second;
    const auto p=packet(t);
    VERIFY(!deadline(p,1,t-1,0) && !deadline(p,1,t,1));
    for (Ns at : {p.until-1,p.until,p.until+1,p.until-guard,p.until-guard-quantum+1})
        VERIFY(!deadline(p,1,at,0));
    VERIFY(deadline(p,1,p.until-guard-quantum,0)==p.until-guard);
    VERIFY(!deadline(packet(UINT64_MAX-1),1,UINT64_MAX-1,0));
    for (int i=0;i<13;++i) {
        Packet bad=p;
        switch(i) {
        case 0: ++bad.config; break;
        case 1: ++bad.capability; break;
        case 2: bad.id=terminal; break;
        case 3: bad.domain=Domain::NM; break;
        case 4: bad.valid=false; break;
        case 5: bad.epoch=UINT64_MAX; break;
        case 6: bad.sampled-=50*ms; break;
        case 7: bad.recorded-=3*period; break;
        case 8: bad.value=std::nan(""); break;
        case 9: ++bad.clock; break;
        case 10: bad.value=1.01; break;
        case 11: ++bad.policy; break;
        default: bad.input=0;
        }
        VERIFY(!deadline(bad,1,t,0));
    }
    std::mt19937 rng(93003);
    for (int i=0;i<10000;++i) {
        const auto at=t+rng()%(25*ms);
        const Ns end=deadline(p,1,at,0);
        const Ns expected=at+guard+quantum<=p.until ? p.until-guard-(p.until-at-guard)%quantum : 0;
        VERIFY(end==expected);
    }
    for (int i=0;i<2;++i) {
        Gate gate;
        Actuator a(1);
        VERIFY(a.apply(p,t+3*ms,gate));
        VERIFY(a.expiry()==p.until-guard && a.value(t+2*ms)==0 && a.value(a.expiry()-1)==.01);
        // F1 sink-first and watchdog-first at the same instant.
        if(i) gate.stop();
        VERIFY(a.value(a.expiry())==0 && !a.service(p.until,gate));
        if(!i) gate.stop();
        VERIFY(a.state()==Life::expired && !a.apply(packet(p.until,2),p.until,gate));
        auto ack=a.stop(p.until,gate,true);
        VERIFY(ack.matches(1,1,p.until) && !ack.matches(2,1,p.until) && !ack.matches(1,2,p.until));
        VERIFY(!ack.matches(1,1,p.until+1));
        a.release(false); a.release(true);
        VERIFY(a.state()==Life::released);
    }
    for (int i=0;i<4;++i) {
        Actuator a(1); Gate gate;
        VERIFY(a.apply(p,t,gate));
        auto next=packet(t+ms,2);
        if (i==0) gate.stop();
        if (i==1) next=p;
        if (i==2) next.input=1;
        if (i==3) next.epoch=2;
        VERIFY(!a.apply(next,t+ms,gate) && gate.stopped());
        VERIFY(!a.service(t-1,gate));
        VERIFY(!a.stop(t+ms,gate,true).at && a.value(t+2*ms)==.01);
        VERIFY(a.value(p.until)==0);
    }
    Slot q;
    for (unsigned i=0;i<8;++i) VERIFY(q.push({p}));
    VERIFY(!q.push({p}));
    Event e;
    for (unsigned i=0;i<8;++i) VERIFY(q.pop(e));
    VERIFY(!q.pop(e));
    Actuator stuck(1,true); Gate g;
    VERIFY(stuck.apply(p,t,g) && !stuck.service(p.until,g) && stuck.value(p.until)==.01);
    VERIFY(!stuck.stop(p.until,g,false).at);
    std::cout<<"ORACLE,10000,2,stuck_uncovered\n";
}
void check(const Report& r) {
    Id last=0;
    for(unsigned i=0;i<r.count;++i) {
        const auto& e=r.events[i];
        VERIFY(e.p.id>last && e.p.issued<=e.published && e.published<=e.dispatched &&
               e.dispatched<=e.applied && e.applied<e.expiry && e.expiry<=e.p.until-guard);
        last=e.p.id;
    }
    VERIFY(r.confirmed() && !r.finalValue);
}
void live() {
    for(unsigned fail=1;fail<=4;++fail) VERIFY(!Runtime::start(1,{},fail));
    VERIFY(!Runtime::start(UINT64_MAX));
    for(int i=0;i<8;++i) {
        Faults f{};
        f.dead=i==0; f.failedStop=i==1; f.failedRelease=i==2; f.stuck=i==3;
        f.ownerDelay=i==4?40*ms:0; f.transportDelay=i==5?40*ms:0;
        f.watchDelay=i==6?60*ms:0;
        auto rt=Runtime::start(1,f);
        VERIFY(rt && rt->publish(packet(stamp())));
        const auto timeout=Clock::now()+std::chrono::milliseconds(200);
        while(!rt->committed() && !rt->closed() && Clock::now()<timeout)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        if (f.dead) (void)rt->publish(packet(stamp(),2));
        if (i>=4) std::this_thread::sleep_for(std::chrono::milliseconds(45));
        const auto& r=rt->finish();
        std::cout<<"LIVE,"<<i<<','<<r.count<<','<<r.watchAt<<','<<r.expired<<','<<r.maxLate<<','
                 <<r.requested<<','<<r.ack.at<<','<<r.finalValue<<','<<int(r.phase)<<','<<int(r.life)<<'\n';
        VERIFY(&rt->finish()==&r && !rt->publish(packet(stamp(),3)));
        if (i==3) { VERIFY(r.count && !r.confirmed() && r.finalValue!=0); continue; }
        check(r);
        if(i==4 || i==5) VERIFY(!r.count && r.watchAt);
        if(i==0 || i==1 || i==6) VERIFY(r.count==1 && r.expired>=r.events[0].expiry);
        if(i==2) VERIFY(r.life==Life::terminalFault);
    }
    { auto rt=Runtime::start(1); VERIFY(rt && rt->publish(packet(stamp()))); }
    for(unsigned hz:{250u,500u,1000u}) {
        unsigned applied=0;
        for(int rep=0;rep<2;++rep) {
            auto rt=Runtime::start(1); VERIFY(rt);
            const auto begin=Clock::now();
            Ns worst=0; unsigned missed=0;
            auto cpu=std::clock();
            for(unsigned i=0;i<100;++i) {
                auto target=begin+std::chrono::nanoseconds(i*(second/hz));
                std::this_thread::sleep_until(target);
                auto late=Ns(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-target).count());
                worst=std::max(worst,late);
                missed+=late>=second/hz;
                if(!rt->closed()) (void)rt->publish(packet(stamp(),i+1));
            }
            bool fault=rt->closed();
            {
                std::array<std::jthread,4> workers;
                for(auto& th:workers) th=std::jthread([&]{for(int n=0;n<100;++n) rt->stop();});
                (void)rt->publish(packet(stamp(),101));
            }
            const auto& r=rt->finish();
            check(r);
            applied+=r.count;
            std::cout<<"STRESS,"<<hz<<','<<rep<<','<<r.count<<','<<worst<<','<<missed<<','<<fault<<','
                     <<r.maxCommit<<','<<r.ack.at-r.requested<<','<<double(std::clock()-cpu)/CLOCKS_PER_SEC<<'\n';
        }
        VERIFY(applied);
    }
}
}
int main(int argc,char** argv) try {
    VERIFY(argc==2);
    if(std::string_view(argv[1])=="oracle") deterministic();
    else if(std::string_view(argv[1])=="threads") live();
    else return 2;
    return 0;
} catch(const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
