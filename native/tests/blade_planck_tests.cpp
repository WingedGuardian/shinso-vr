#include "../src/blade_planck.hpp"
#include "../src/blade_controller.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#include <thread>
namespace b=shinso::blade;
int checks=0;
void check(bool ok,const char* msg){++checks;if(!ok)throw std::runtime_error(msg);}
struct API {
    std::array<double,3> values{9,8,7};
    int calls=0,fail=-1,throwAt=-1;bool writeThenThrow=false;
    bool SetSettingDouble(const char* key,double value) {
        ++calls;std::string s{key};const auto i=s=="hitSwingSpeedThreshold"?0:s=="hitStabSpeedThreshold"?1:2;
        if(calls==throwAt){if(writeThenThrow)values[i]=value;throw std::runtime_error("setter");}
        if(i==fail)return false;
        values[i]=value;return true;
    }
};
struct Engine {
    struct Resources {bool managed=true;std::array<double,3> baseline{5,2,1};bool valid()const{return true;}};
    API api;b::PlanckGate<API> gate;
    b::Observation out{true,true,true,false,true,b::Form::base,2,100,200,1};
    std::vector<bool> requests;bool throwEquip=false,throwEvent=false;bool immediate=true;
    bool admit(const Resources& r){return releaseSettings() && (!r.managed || gate.configure(&api,r.baseline));}
    bool releaseSettings(){return gate.restore();}
    bool maintainSettings(const Resources& r,bool extend){return !r.managed || gate.apply(extend);}
    std::int64_t clock(){return 1;}
    b::Observation observe(const Resources&,bool){return out;}
    std::uint32_t targetId(const Resources&,bool e){return e?0x862:0x86f;}
    void equip(const Resources& r,bool extend){
        check(out.onMain,"equip Main only");
        if(r.managed){if(!gate.apply(extend))throw std::runtime_error("gate failed");
            check(api.values==(extend?std::array<double,3>{0,0,0}:r.baseline),"gate precedes equip");}
        requests.push_back(extend);if(throwEquip)throw std::runtime_error("equip failed");
        if(immediate)out.equipped=extend?b::Form::extended:b::Form::base;
    }
    void event(const Resources&,bool,std::int32_t){if(throwEvent)throw std::runtime_error("event failed");}
    void log(const b::TransitionLog&){}
    void logEdge(const b::EdgeRecord&,std::uint64_t){}
    void logStatus(std::int32_t,std::uint64_t,const char*){}
};
struct F {
    Engine e;b::Controller<Engine> c{e};int token=c.begin({},1,.25f);
    void run(double t){c.service(c.key(),t,1,99);}
    void sample(bool value,double t){c.sample(c.key(),value,t,1,77);}
    void extend(){run(1);sample(true,1.01);run(1.01);run(1.02);}
    void restored(){check(e.api.values==std::array<double,3>{5,2,1} && !e.gate.pending(),"configured baseline restored");}
};
void unit(){
    API a;b::PlanckGate<API> g;
    check(!g.configure(nullptr,{5,2,1}),"missing API refused");
    check(!g.configure(&a,{-1,2,1}),"negative baseline refused");
    check(!g.configure(&a,{std::numeric_limits<double>::quiet_NaN(),2,1}),"NaN refused");
    check(!g.configure(&a,{std::numeric_limits<double>::infinity(),2,1}),"infinite refused");
    check(g.configure(&a,{6,3,1.5}) && a.calls==0,"configuration performs no reads or writes");
    check(g.apply(true) && a.values==std::array<double,3>{0,0,0},"open zeroes all");
    a.values={22,23,24};check(g.apply(true)&&a.values==std::array<double,3>{0,0,0},"reassert does not adopt transient external values");
    check(g.restore()&&a.values==std::array<double,3>{6,3,1.5},"restore supplied INI not prior live values");
    auto count=a.calls;check(g.restore()&&a.calls==count,"duplicate cleanup zero writes");
    check(g.apply(true)&&g.restore(),"repeat extension");
    for(int i=0;i<3;++i){
        a.fail=i;check(!g.apply(true),"partial open failure rejected");
        check(g.pending()==(1u<<i),"only failed restoration remains owned");
        check(!g.configure(&a,{12,13,14}),"new baseline cannot erase failed restore");
        a.fail=-1;check(g.restore()&&a.values==std::array<double,3>{6,3,1.5},"pending retry uses old baseline");
    }
    a.writeThenThrow=true;a.throwAt=a.calls+2;
    check(!g.apply(true)&&!g.pending()&&a.values==std::array<double,3>{6,3,1.5},"throw after write compensated");
}
void lifecycle(){
    for(int mode=0;mode<12;++mode){F f;f.extend();check(f.e.api.values==std::array<double,3>{0,0,0},"initial native gate open");
        auto stale=f.c.key();
        if(mode==0){f.sample(false,1.03);f.run(1.03);check(f.e.api.values[0]==0,"debounce retains gate with extended blade");f.run(1.27);}
        if(mode==1)f.c.suspend(f.token,true);
        if(mode==2)f.c.end(f.token);
        if(mode==3){f.e.out.menu=true;f.run(1.03);}
        if(mode==4){f.e.out.connected=false;f.run(1.03);}
        if(mode==5){f.e.out.alive=false;f.run(1.03);}
        if(mode==6){f.e.out.equipped=b::Form::other;f.run(1.03);}
        if(mode==7)f.run(1.6);
        if(mode==8)f.c.worldReset();
        if(mode==9){std::thread t([&]{f.c.dispatchFailure(stale);});t.join();}
        if(mode==10){std::thread t([&]{f.c.end(f.token);});t.join();}
        if(mode==11){f.e.out.onMain=false;f.run(1.03);}
        f.restored();
        if(mode==8 || mode==9){auto calls=f.e.api.calls;f.c.worldReset();f.c.service(stale,2,1,99);check(f.e.api.calls==calls,"reset and stale tasks do not re-write settings");}
    }
    for(int mode=0;mode<3;++mode){F f;f.run(1);f.sample(true,1.01);
        f.e.throwEquip=mode==0;f.e.throwEvent=mode==1;if(mode==2)f.e.api.fail=1;
        f.run(1.01);check(f.c.state(f.token)==-2,"failure returns legacy fault");
        if(mode==2){check(f.e.requests.empty(),"failed gate prevents equip");f.e.api.fail=-1;check(f.c.end(f.token),"failed cleanup can retry");}
        f.restored();
    }
    {F f;f.extend();f.sample(false,1.03);f.run(1.27);f.run(1.28);f.restored();f.sample(true,1.53);f.run(1.53);f.run(1.54);check(f.e.api.values[0]==0,"second extension works");
     f.c.end(f.token);f.run(1.55);f.run(1.56);f.restored();auto newToken=f.c.begin({true,{6,4,2}},2,.25f);check(newToken>f.token,"second activation admitted");f.token=newToken;f.run(2);f.sample(true,2.01);f.run(2.01);f.run(2.02);f.c.end(f.token);check(f.e.api.values==std::array<double,3>{6,4,2},"second activation new baseline");}
    {F f;f.extend();f.e.api.values={99,99,99};f.sample(true,1.04);f.run(1.04);check(f.e.api.values==std::array<double,3>{0,0,0},"settled native service reasserts without reads");}
    {F f;f.extend();f.e.api.fail=0;f.c.worldReset();check(f.c.begin({},2,.25f)<0,"restore failure blocks new owner");f.e.api.fail=-1;check(f.c.begin({},2,.25f)>0,"new owner after successful restoration");}
    {Engine e;b::Controller<Engine> c(e);auto t=c.begin({false,{}},1,.25f);c.service(c.key(),1,1,99);c.sample(c.key(),true,1.01,1,77);c.service(c.key(),1.01,1,99);check(t>0 && e.api.calls==0,"legacy API does not own PLANCK");}
    {F f;f.run(1);f.e.immediate=false;f.sample(true,1.01);f.run(1.01);f.c.end(f.token);f.restored();f.run(1.5);f.restored();f.run(3.02);f.restored();check(f.c.state(f.token)==-2,"pending equip timeout cannot reopen released gate");}
    for(int mode=0;mode<4;++mode){F f;f.run(1);f.e.immediate=false;f.sample(true,1.01);f.run(1.01);
        if(mode==0)f.e.out.menu=true;if(mode==1)f.e.out.connected=false;if(mode==2)f.e.out.alive=false;
        f.run(mode==3?1.6:1.03);f.restored();check(f.e.requests.size()==1,"pending equip is not replayed during safety restore");}
}
int main(){try{unit();lifecycle();std::cout<<checks<<" native gate/controller checks passed (fake API, no game)\n";return 0;}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
