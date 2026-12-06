#include "../src/shikai_core.hpp"
#include <array>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
using namespace shinso::shikai;
int main() {
    int checks=0;
    const auto check=[&](bool value){++checks;if(!value){std::cerr<<"failed "<<checks<<'\n';std::exit(1);}};
    for(bool block:{false,true}) {
        const float hp=block?400.f:800.f;const auto level=static_cast<std::uint16_t>(block?40:80);
        check(launchable(hp-1,level-1,block));check(!launchable(hp,level-1,block));
        check(!launchable(hp-1,level,block));check(!launchable(std::numeric_limits<float>::quiet_NaN(),1,block));
    }
    check(inside(250,0,0));check(inside(0,-250,0));check(!inside(250.01f,0,0));check(!inside(150,150,150));
    check(inside(200,0,0));check(inside(0,-200,0));check(inside(0,0,250));check(!inside(0,0,250.01f));
    check(inside(150,150,0));check(!inside(200,200,0));
    for(const auto v:std::vector<std::array<float,3>>{{0,1,0},{1,0,0},{-1,0,0},{0,-1,0},{0,0,1},{0,0,-1},{.6f,0,.8f},{0,-.8f,-.6f}}) {
        const auto a=angles(v[0],v[1],v[2]);
        check(std::abs(std::sin(a.z)*std::cos(a.x)-v[0])<.0001f);
        check(std::abs(std::cos(a.z)*std::cos(a.x)-v[1])<.0001f);
        check(std::abs(-std::sin(a.x)-v[2])<.0001f);
    }
    check(!inside(std::numeric_limits<float>::infinity(),0,0));check(force==15.f);
    for(bool nearFirst:{false,true}) {
        Claims oldShot,newShot;
        check(oldShot.snapshot(11,true)->blocking); // read before stagger changes blocking
        check(oldShot.snapshot(11,false)->blocking);
        check(oldShot.claim(11)); // first accepted reaction, whichever path wins
        check(!oldShot.claim(11));check(!oldShot.claim(11));
        check(newShot.snapshot(11,false).has_value());check(newShot.claim(11));
        check(!oldShot.claim(11)); // delayed original cannot claim new cast
        check(oldShot.snapshot(12,nearFirst).has_value());
        // Rejected effect does not call claim; later accepted recipient can.
        check(oldShot.claim(12));oldShot.invalidate();check(!oldShot.claim(13));
        check(!oldShot.snapshot(13,false));check(!oldShot.valid());
    }
    Claims race;check(race.snapshot(123,false).has_value());
    std::atomic<int> issued=0;std::vector<std::thread> workers;
    for(int i=0;i<8;++i)workers.emplace_back([&]{if(race.claim(123))++issued;});
    for(auto& w:workers)w.join();check(issued==1);
    int outer=1,foreign=2;int* slot=nullptr;
    {Scope<int> a(slot,&outer);check(slot==&outer);
        {Scope<int> b(slot,nullptr);check(slot==nullptr);
            {Scope<int> c(slot,&foreign);check(slot==&foreign);}check(slot==nullptr);
        }check(slot==&outer);
    }check(slot==nullptr);
    check(!race.snapshot(0,false));check(!race.claim(999));
    struct Effect {float magnitude;};
    for(bool block:{false,true})for(bool accepts:{false,true})for(bool constructs:{false,true}) {
        Effect effect{250.f};bool observed=false;int originals=0,reactions=0,previousCalls=0;
        const auto accepted=applyOnce([&]{++originals;
            if(constructs)created(&effect,[&](auto*){++previousCalls;},block,observed);
            return accepts;
        },observed,[&]{++reactions;});
        check(accepted==accepts);check(originals==1);check(previousCalls==(constructs?1:0));
        check(reactions==(accepts&&constructs?1:0));check(effect.magnitude==(block&&constructs?125.f:250.f));
    }
    Effect effect{250};bool observed=false;
    created(&effect,[](auto* e){e->magnitude=300;},true,observed);
    check(observed && effect.magnitude==150); // preserves preceding callback then scales
    observed=false;created<Effect>(nullptr,[](auto*){},true,observed);check(!observed);
    effect.magnitude=250;observed=false;int foreignPrevious=0;
    created(&effect,[&](auto*){++foreignPrevious;},true,observed,[](auto*){return false;});
    check(!observed && effect.magnitude==250 && foreignPrevious==1);
    int calls=0;bool observedBeforeThrow=true;volatile bool throwNow=true;
    try{applyOnce([&]()->bool{++calls;if(throwNow)throw 1;return true;},observedBeforeThrow,[]{std::exit(2);});}catch(int){}
    check(calls==1); // uncertain native acceptance never replays
    Claims freshCast;freshCast.snapshot(7,false);int refreshReaction=0;
    const bool didNotCreate=false;
    check(applyOnce([]{return true;},didNotCreate,[&]{if(freshCast.claim(7))++refreshReaction;},true));
    check(refreshReaction==1); // native accepted refresh still belongs to this new shot
    applyOnce([]{return true;},didNotCreate,[&]{if(freshCast.claim(7))++refreshReaction;},true);
    check(refreshReaction==1);
    std::cout<<checks<<" Shikai production-core checks passed\n";
}
