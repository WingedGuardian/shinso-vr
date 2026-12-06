#include "../src/blade_dispatch.hpp"
#include <iostream>
#include <stdexcept>
#include <vector>
namespace b=shinso::blade;
int checks=0;
void check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
struct Engine {
    struct Resources {bool valid()const{return true;}};
    int observes=0,writes=0;std::vector<std::string> statuses;
    b::Observation observe(const Resources&,bool){++observes;return {true,true,true,false,true,b::Form::base,2,0,0,0,0x858};}
    void equip(const Resources&,bool){++writes;}
    std::uint32_t targetId(const Resources&,bool)const{return 0x862;}
    void event(const Resources&,bool,int){++writes;}
    std::int64_t clock(){return 1;}
    void log(const b::TransitionLog&){}
    void logEdge(const b::EdgeRecord&,std::uint64_t){}
    void logStatus(int,std::uint64_t,const char* status){statuses.emplace_back(status);}
};
void basic(){
    b::DispatchGate gate;b::Key k{1,4,2};
    check(gate.select(k,k,40164,11252,11252,1)==b::Dispatch::retry,"actual failing worker not promoted");
    check(gate.select(k,k,11252,11252,11252,1.01)==b::Dispatch::gameThread,"engine and loader main agree");
    check(gate.select(k,k,40164,11252,11252,10)==b::Dispatch::retry,"worker after good main starts a fresh bounded wait");
    check(gate.select(k,k,40164,11252,11252,11.999)==b::Dispatch::retry,"no early dispatch timeout");
    check(gate.select(k,k,40164,11252,11252,12)==b::Dispatch::timedOut,"two second starvation bound");
    check(gate.select(k,k,11252,11252,11252,12.01)==b::Dispatch::gameThread,"main resets waiting state");
    check(gate.select(k,k,11252,11252,40164,20)==b::Dispatch::retry,"engine mismatch never grants load thread authority");
    check(gate.select(k,k,11252,11252,0,20.1)==b::Dispatch::retry,"missing engine identity refuses");
    check(gate.select(k,k,11252,0,11252,20.2)==b::Dispatch::retry,"missing load identity refuses");
    check(gate.select(k,k,0,0,0,20.3)==b::Dispatch::retry,"zero is never a valid thread");
    auto stale=k;--stale.epoch;
    check(gate.select(stale,k,11252,11252,11252,21)==b::Dispatch::stale,"main cannot revive stale task");
    check(gate.select({},k,11252,11252,11252,21)==b::Dispatch::stale,"inactive task skipped");
    auto next=k;++next.epoch;
    check(gate.select(next,next,40164,11252,11252,22)==b::Dispatch::retry,"new epoch gets own retry deadline");
    check(gate.select(k,next,40164,11252,11252,25)==b::Dispatch::stale,"old task cannot expire replacement epoch");
    check(gate.select(next,next,11252,11252,11252,25.1)==b::Dispatch::gameThread,"replacement can still execute");
}
void actualController(){
    Engine e;b::Controller<Engine> controller{e};b::DispatchGate gate;
    const auto token=controller.begin({},1,.25f);auto key=controller.key();
    int entries=0;
    auto entry=[&](b::Key task,unsigned thread,double now){
        ++entries; // Production logs every entry, even rejected or stale ones.
        auto d=gate.select(task,controller.key(),thread,11252,11252,now);
        if(d==b::Dispatch::gameThread)controller.service(task,now,1,thread);
        else if(d==b::Dispatch::timedOut)controller.dispatchFailure(task);
        return d;
    };
    check(entry(key,40164,1)==b::Dispatch::retry,"first worker skips");
    check(e.observes==0 && e.writes==0 && controller.state(token)>0,"skip does not observe actor, write, or fault session");
    check(entry(key,11252,1.1)==b::Dispatch::gameThread,"next real game drain can service same session");
    check(e.observes==1 && controller.state(token)>0,"admission survives earlier worker");
    const auto before=e.observes;
    check(entry(key,77,1.2)==b::Dispatch::retry,"controller thread cannot masquerade as main");
    check(entry(key,88,1.3)==b::Dispatch::retry,"watchdog thread cannot masquerade as main");
    check(e.observes==before && e.writes==0,"neither off-thread path touches actors");
    check(entry(key,40164,3.2)==b::Dispatch::timedOut,"worker-only starvation faults boundedly");
    check(controller.state(token)==-2 && e.observes==before && e.writes==0,"timeout relinquishes authority without actor observation");
    check(e.statuses.back()=="game_thread_dispatch_timeout_papyrus_reconcile","precise timeout provenance");
    check(entries==5,"one diagnostic entry per attempted drain");
    const auto newToken=controller.begin({},4,.25f);auto newKey=controller.key();
    controller.dispatchFailure(key);
    check(controller.state(newToken)>0,"stale timeout cannot kill later Begin");
    controller.suspend(newToken,true);controller.dispatchFailure(newKey);
    check(controller.state(newToken)>0,"stale timeout cannot kill new suspend epoch");
    controller.dispatchFailure(controller.key());
    check(controller.state(newToken)==-2 && e.writes==0,"current dispatch failure is idempotent cleanup");
}
int main(){try{basic();actualController();std::cout<<checks<<" blade dispatch checks passed (production gate/controller, no game)\n";return 0;}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
