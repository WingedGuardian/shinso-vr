#include <cstdint>
#include "../src/blade_higgs.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
namespace b=shinso::blade;
int checks=0;
void check(bool ok,const char* msg){++checks;if(!ok)throw std::runtime_error(msg);}
struct API {
    double value=0.5;
    bool known=true,failSet=false,throwSet=false,writeThenThrow=false,throwGet=false;
    int sets=0,gets=0;
    bool GetSettingDouble(const char* key,double& out){
        ++gets;if(throwGet)throw std::runtime_error("get");
        if(!known || std::string{key}!="handWeaponCollisionEnableDelay")return false;
        out=value;return true;
    }
    bool SetSettingDouble(const char* key,double v){
        ++sets;
        if(throwSet){if(writeThenThrow)value=v;throw std::runtime_error("set");}
        if(failSet || !known || std::string{key}!="handWeaponCollisionEnableDelay")return false;
        value=v;return true;
    }
};
int main(){
    try{
        {API a;b::HiggsDelayGate<API> g;
         check(g.configure(nullptr) && !g.active(),"missing HIGGS is optional");
         check(g.apply(true) && g.apply(false) && !g.pending(),"no-op without HIGGS");}
        {API a;b::HiggsDelayGate<API> g;
         check(g.configure(&a) && g.active() && g.baseline()==0.5 && a.sets==0,"configure reads the baseline, writes nothing");
         check(g.apply(true) && a.value==0.1 && g.pending(),"open lowers the delay to HIGGS default 0.1");
         check(g.apply(true) && a.value==0.1,"reassert is idempotent");
         check(g.apply(false) && a.value==0.5 && !g.pending(),"close restores the player's value");}
        {API a;a.known=false;b::HiggsDelayGate<API> g;
         check(g.configure(&a) && !g.active(),"unknown setting disables the gate");
         check(g.apply(true) && a.sets==0,"inactive gate never writes");}
        {API a;a.value=std::numeric_limits<double>::quiet_NaN();b::HiggsDelayGate<API> g;
         check(g.configure(&a) && !g.active(),"NaN baseline refused");}
        {API a;a.value=-1;b::HiggsDelayGate<API> g;
         check(g.configure(&a) && !g.active(),"negative baseline refused");}
        {API a;a.throwGet=true;b::HiggsDelayGate<API> g;
         check(g.configure(&a) && !g.active(),"throwing getter disables the gate");}
        {API a;b::HiggsDelayGate<API> g;g.configure(&a);a.failSet=true;
         check(!g.apply(true) && !g.pending() && a.value==0.5,"failed open leaves value and nothing pending");}
        {API a;b::HiggsDelayGate<API> g;g.configure(&a);a.throwSet=true;a.writeThenThrow=true;
         check(!g.apply(true) && g.pending(),"write-then-throw stays pending");
         a.throwSet=false;
         check(g.restore() && a.value==0.5 && !g.pending(),"later restore recovers the baseline");}
        {API a;b::HiggsDelayGate<API> g;g.configure(&a);g.apply(true);a.failSet=true;
         check(!g.apply(false) && g.pending() && a.value==0.1,"failed restore stays pending");
         check(!g.configure(&a) && g.baseline()==0.5,"reconfigure never adopts our own lowered value as the baseline");
         a.failSet=false;
         check(g.configure(&a) && a.value==0.5 && g.baseline()==0.5,"reconfigure restores first, then rereads");}
        {API a;b::HiggsDelayGate<API> g;g.configure(&a);g.apply(true);
         a.value=0.0;g.apply(false);a.value=0.3;
         check(g.configure(&a) && g.baseline()==0.3,"a changed player value is picked up at the next begin");}
        {API a;a.value=0.03;b::HiggsDelayGate<API> g;g.configure(&a);
         check(g.apply(true) && a.value==0.03,"never raises a player value already below 0.1");
         check(g.apply(false) && a.value==0.03,"restores that value");}
        std::cout<<"blade-higgs: "<<checks<<" checks passed\n";return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<"\n";return 1;}
}
