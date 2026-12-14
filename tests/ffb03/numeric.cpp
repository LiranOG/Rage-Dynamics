#include "common.hpp"
#include "tests/sim/loop.hpp"
#include <random>
#include <limits>
using namespace rdsim;
Ns unsafeAt{};
namespace {
void controls() {
    Config cfg;
    const auto good = cfg.solver.get();
    auto session = cfg.session.get();
    VERIFY(eligible(good, session, {}));
    for (double x : {0., -1., 1e-20, std::numeric_limits<double>::infinity(), std::nan("")}) {
        auto d = good;
        d.p.damping = x;
        VERIFY(!eligible(d, session, {}));
        if (!(x >= 0 && x <= 10))
            VERIFY(evaluate(d,{0,1,3}).fault == Fault::number);
    }
    for (int i=0; i<7; ++i) {
        auto d=good;
        switch(i) {
        case 0: d.enabled[1]=false; break;
        case 1: d.budget[1]=0; break;
        case 2: d.budget[2]=-.1; break;
        case 3: d.p.frictionSpeed=0; break;
        case 4: d.p.lockRamp=0; break;
        case 5: d.revision=0; break;
        default: d.budgetTotal=.5;
        }
        VERIFY(!eligible(d,session,{}));
        VERIFY(evaluate(d,{0,1,3}).fault==Fault::number);
    }
    session.userGain=0;
    VERIFY(!eligible(good,session,{}));
    session=cfg.session.get(); session.domain=Domain::NM;
    VERIFY(!eligible(good,session,{}));
    session=cfg.session.get(); ++session.capabilityRevision;
    VERIFY(!eligible(good,session,{}));
    for (unsigned n : {0u,1u,17u,UINT32_MAX}) {
        auto d=frozen; d.halfCycles=n;
        OscillationDetector invalid(d);
        VERIFY(invalid.latched());
        invalid.reset();
        VERIFY(invalid.observe(origin,0));
    }
    Monitor mon;
    VERIFY(mon.begin(1) && mon.observe(1,origin,0)==Trip::clear);
    VERIFY(mon.observe(1,origin,0)==Trip::invalid && !mon.begin(1));
    VERIFY(mon.begin(2) && mon.observe(2,origin,0)==Trip::clear);
    VERIFY(mon.observe(2,origin+11*ms,.3)==Trip::invalid);
    VERIFY(mon.begin(3) && mon.observe(3,1,1e308)==Trip::speed);
    VERIFY(mon.observe(3,2,0)==Trip::speed && !mon.begin(2));
    VERIFY(mon.begin(4) && mon.observe(4,0,0)==Trip::invalid);
    VERIFY(mon.begin(5) && mon.observe(5,1,std::nan(""))==Trip::invalid);
    VERIFY(mon.begin(6) && mon.observe(5,1,0)==Trip::invalid && !mon.begin(UINT64_MAX));
}
void analytic(bool held) {
    unsigned seed=held?41000:31000;
    const std::vector<double> frequencies=held?std::vector<double>{.75,.93,1.19,1.41,1.63,2.25}
                                               :std::vector<double>{.8,1,1.5,2};
    for (double hz:frequencies) for (unsigned rate:{250u,500u,1000u}) for(int jitter:{0,1})
        for(int kind=0;kind<8;++kind,++seed) {
            std::mt19937 rng(seed);
            auto uniform=[&](){return double(rng())/4294967296.;};
            const double phase=6.283185307179586*uniform();
            Monitor mon;
            VERIFY(mon.begin(1));
            Trip why=Trip::clear;
            Ns elapsed=0;
            for (; elapsed<=6*second; elapsed+=Ns(double(second/rate)*(1+jitter*.1*(uniform()-.5)))) {
                const double t=double(elapsed)/1e9;
                double a=phase+6.283185307179586*hz*t;
                if(kind==6 && t>=2) a+=1.2;
                double v=.8*std::sin(a);
                switch(kind) {
                case 0: v=(.65+.4*t)*std::sin(a); break;
                case 1: v=0; break;
                case 3: v*=std::exp(-.3*t); break;
                case 4: v=t>=1 && t<1.02 ? 1.7 : 0; break;
                case 5: if(t<.3 || t>.3+2/hz) v=0; break;
                case 7: if(t>=2) v=0; break;
                }
                if(jitter) v=.002*std::round((v+.004*(uniform()-.5))/.002);
                why=mon.observe(1,origin+elapsed,v);
                if(why!=Trip::clear) break;
            }
            std::cout<<"TRACE,"<<(held?"hold":"dev")<<','<<seed<<','<<hz<<','<<rate<<','<<jitter<<','<<kind
                     <<','<<int(why)<<','<<(why==Trip::clear?0:elapsed)<<','<<(kind?0:8375000000ULL-elapsed)<<'\n';
            VERIFY(kind ? why==Trip::clear : why==Trip::growth && elapsed<=3500*ms);
        }
}
std::string damping(double c) {
    auto text=readConfig("solver");
    const std::string key="damping_s_per_rad=";
    const auto i=text.find(key)+key.size();
    return text.replace(i,text.find('\n',i)-i,std::to_string(c));
}
void known() {
    const auto session=readConfig("session"), solver=damping(0);
    for(unsigned seed:{1080u,1082u,1176u,1177u,1178u,1179u}) for(Ns h:{100000,25000}) {
        Spec s;
        s.seed=seed; s.record=true; s.step=h;
        s.plant={seed<1100?.02:.08,.005,.01,.05,8,3,.001,20*ms};
        s.theta0=seed%2?2.45:.6; s.omega0=seed%2?3.:0.;
        s.solverHz=seed%4>=2?1000:250;
        s.solver=solver; s.session=session;
        unsafeAt=0;
        const auto m=run(s);
        VERIFY(!m.setup && m.fault==Fault::none && m.label==Label::inconclusive);
        Monitor mon;
        VERIFY(mon.begin(1));
        OscillationDetector old(frozen);
        Ns at=0;
        Trip why{};
        for(auto [t,v]:m.samples) {
            VERIFY(!old.observe(t,v));
            if(!at && (why=mon.observe(1,t,v))!=Trip::clear) at=t;
        }
        std::cout<<"K1,"<<seed<<','<<h<<','<<m.peakLate/m.peakEarly<<','<<m.stopHits<<','<<int(why)
                 <<','<<at-origin<<','<<unsafeAt-origin<<','<<unsafeAt-at<<'\n';
        VERIFY(m.peakLate>1.05*m.peakEarly && at && at-origin<second && at<unsafeAt);
        VERIFY(why==Trip::speed || why==Trip::growth);
    }
}
void matrix() {
    const auto session=readConfig("session");
    Config cfg;
    unsigned seed=51000,count=0;
    for(double j:{.04,.08}) for(double g:{2.,9.}) for(Ns delay:{0,20})
    for(double c:{0.,.1,.3}) for(unsigned hz:{250u,500u,1000u}) {
        const auto solver=damping(c);
        Spec s;
        s.seed=seed++; s.plant={j,.005,.01,.05,g,3,.001,delay*ms};
        s.theta0=.15; s.solverHz=hz; s.solver=solver; s.session=session;
        auto a=run(s);
        s.step=25000;
        auto b=run(s);
        const auto d=SolverConfig::load(solver,cfg.error).value().get();
        const bool allow=eligible(d,cfg.session.get(),{j,g,delay*ms,hz});
        std::cout<<"MATRIX,"<<s.seed<<','<<j<<','<<g<<','<<delay<<','<<c<<','<<hz<<','<<allow<<','
                 <<name(a.label)<<','<<name(b.label)<<','<<a.maxSpeed<<','<<b.maxSpeed<<','
                 <<std::abs(a.minSigned-b.minSigned)<<'\n';
        VERIFY(!a.setup && !b.setup && allow==(j==.08 && g==2 && !delay && c==.1));
        if (allow) {
            ++count;
            for(const auto* m:{&a,&b}) {
                VERIFY(m->fault==Fault::none && m->label==Label::stable && m->maxSpeed<2.5);
                for(auto n:m->clipped) VERIFY(!n);
            }
            VERIFY(std::abs(a.minSigned-b.minSigned)<.002);
        }
    }
    VERIFY(count==3);
}
}
int main(int argc,char** argv) try {
    VERIFY(argc==2);
    std::string_view group=argv[1];
    if(group=="development") { controls(); analytic(false); known(); }
    else if(group=="held") analytic(true);
    else if(group=="matrix") matrix();
    else return 2;
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
