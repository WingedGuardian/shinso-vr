#include "../src/blade_mailbox.hpp"
#include <functional>
#include <iostream>
#include <thread>
#include <vector>
namespace b=shinso::blade;
int checks=0;
void check(bool ok,const char* text){++checks;if(!ok)throw std::runtime_error(text);}
struct F {
    b::Mailbox box;std::vector<b::Mail> posts;b::Key key{1,4,2};
    b::PostResult post(const b::Mail& mail){posts.push_back(mail);return {true,0};}
    b::MailResult request(double now=2){return box.request(key,now,static_cast<std::int64_t>(now*1000),77,[&](const auto& m){return post(m);});}
    b::MailResult receive(const b::Mail& mail,unsigned thread=99,unsigned owner=99,unsigned load=99,unsigned main=99){return box.receive(mail.kind,mail.ticket,mail.key.epoch,key,thread,owner,load,main);}
    void ready(){
        check(box.bind(99,99,99),"bootstrap binds to actual/load owner");
        const auto p=box.probe(99,1,1000,88,[&](const auto& m){return post(m);});
        check(p.decision==b::MailDecision::posted && !box.ready(),"queued is not qualified");
        check(receive(p.mail).decision==b::MailDecision::probePassed && box.ready(),"probe receipt qualifies affinity");
    }
};
void qualification(){
    F f;check(!f.box.ready(),"no default admission");
    check(f.request().decision==b::MailDecision::notReady,"Begin-equivalent refuses unqualified transport");
    check(f.box.bind(99,99,99),"bootstrap valid");
    check(f.box.probe(0,1,1000,88,[&](const auto& m){return f.post(m);}).decision==b::MailDecision::deferred,"unpublished Main defers without post");
    check(f.posts.empty(),"no early probe while Main uninitialized");
    auto p=f.box.probe(99,5,5000,88,[&](const auto& m){return f.post(m);});
    check(p.decision==b::MailDecision::posted && f.posts.size()==1,"one probe posted after Main publication");
    check(f.box.needsWatchdog() && !f.box.ready(),"pending probe does not open admission");
    check(f.box.probe(99,6,6000,88,[&](const auto& m){return f.post(m);}).decision==b::MailDecision::none,"probe cannot be posted twice");
    check(f.receive(p.mail).decision==b::MailDecision::probePassed,"late startup receipt may qualify; no active-service deadline yet");
    check(f.box.ready() && !f.box.needsWatchdog(),"idle proof stops bootstrap polling");
    check(f.receive(p.mail).decision==b::MailDecision::stale && f.box.ready(),"duplicate proof harmless");
    check(!f.box.bind(99,99,99),"one window binding only");
    for(unsigned mismatch=0;mismatch<4;++mismatch){F a;a.ready();a.request();auto mail=a.posts.back();unsigned ids[]{99,99,99,99};ids[mismatch]=22;check(a.receive(mail,ids[0],ids[1],ids[2],ids[3]).decision==b::MailDecision::identityRejected,"every affinity component is mandatory");check(!a.box.ready(),"identity failure closes admission");}
    for(auto ids:std::vector<std::vector<unsigned>>{{0,0,0},{77,99,99},{99,77,99},{99,99,77}}){F a;check(!a.box.bind(ids[0],ids[1],ids[2]) && a.box.proof()==b::Proof::failed,"bad bootstrap fails closed");}
    {F a;a.box.bind(99,99,99);auto p2=a.box.probe(99,1,1000,88,[](const auto&){return b::PostResult{false,5};});check(p2.decision==b::MailDecision::postFailed && p2.error==5 && !a.box.ready(),"failed self-check post is terminal");}
    {F a;a.box.bind(99,99,99);auto p2=a.box.probe(99,1,1000,88,[](const auto&)->b::PostResult{throw std::runtime_error("post");});check(p2.decision==b::MailDecision::postFailed && p2.error==0xffffffff,"probe exception stays inside transport boundary");}
}
void coalescing(){
    F f;f.ready();const auto before=f.posts.size();auto p=f.request();
    check(p.decision==b::MailDecision::posted,"service queued");
    for(int i=0;i<1000;++i)f.request(2.1);
    check(f.posts.size()==before+1,"thousand requests coalesce into one private message");
    check(f.receive(p.mail).decision==b::MailDecision::execute && f.box.executing(),"service owns execution gate");
    check(f.request(2.2).decision==b::MailDecision::coalesced,"no repost while handler executes");
    check(f.receive(p.mail).decision==b::MailDecision::reentrant,"nested private dispatch rejected");
    f.box.complete(p.mail.ticket+1);check(f.box.executing(),"wrong completion cannot free active gate");
    f.box.complete(p.mail.ticket);check(!f.box.executing(),"completion releases gate without posting");
    check(f.posts.size()==before+1,"completion never recursively posts");
    auto next=f.request(2.3);check(next.mail.ticket>p.mail.ticket,"per-post ticket never reused");
    check(f.receive(p.mail).decision==b::MailDecision::stale,"old same-generation receipt cannot consume new post");
    check(f.receive(next.mail).decision==b::MailDecision::execute,"new post survives stale receipt");f.box.complete(next.mail.ticket);
    std::atomic_int posted=0;std::vector<std::thread> threads;
    for(int n=0;n<8;++n)threads.emplace_back([&]{for(int i=0;i<100;++i)f.box.request(f.key,3,3000,77,[&](const auto&){++posted;return b::PostResult{true,0};});});
    for(auto& t:threads)t.join();check(posted==1,"concurrent edges/watchdog still post only once");
}
void timeouts(){
    F f;f.ready();auto p=f.request(2);
    check(!f.box.expire(f.key,3.999).expired,"no premature timeout");
    auto expired=f.box.expire(f.key,4);check(expired.expired && expired.key.token==f.key.token,"undelivered receipt expires at two seconds outside handler");
    check(f.receive(p.mail).decision==b::MailDecision::stale,"late timed-out message cannot act");
    check(!f.box.expire(f.key,8).expired && f.box.ready(),"timeout reported once, transport proof preserved");
    auto q=f.request(8);check(f.receive(q.mail).decision==b::MailDecision::execute,"qualified transport can serve a later request");
    check(f.request(9).decision==b::MailDecision::coalesced,"executing service coalesces a later request");
    check(!f.box.expire(f.key,20).expired,"never expire an executing actor call");f.box.complete(q.mail.ticket);
    check(!f.box.expire(f.key,20).expired,"request during execution cannot create an undelivered clock after completion");
    auto z=f.box.request(f.key,21,21000,77,[](const auto&){return b::PostResult{false,1816};});
    check(z.decision==b::MailDecision::postFailed && z.error==1816,"OS post failure copied");
    auto retry=f.request(21.5);check(retry.decision==b::MailDecision::posted && retry.mail.ticket>z.mail.ticket,"failed posts retry only on later request");
    check(f.box.expire(f.key,23).expired,"failed-post retry does not reset original deadline");
    auto a=f.request(24);auto old=f.key;++f.key.epoch;
    check(f.request(24.1).decision==b::MailDecision::coalesced,"epoch change does not add messages while old one is queued");
    check(!f.box.expire(old,30).expired,"stale timeout key cannot expire a new wait generation");
    check(f.box.expire(f.key,26.2).expired,"stale snapshot cannot reset replacement epoch's two-second clock");
    check(f.receive(a.mail).decision==b::MailDecision::stale,"End/load/suspend epoch rejects queued service");
    auto fresh=f.request(30.1);check(f.receive(fresh.mail).decision==b::MailDecision::execute,"replacement epoch is serviceable");f.box.complete(fresh.mail.ticket);
    {F x;x.ready();auto c=x.request();x.key={};check(x.receive(c.mail).decision==b::MailDecision::stale,"closed world cannot execute queued work");}
    {F x;x.ready();auto c=x.request();x.box.fail();check(!x.box.ready() && x.receive(c.mail).decision==b::MailDecision::stale,"endpoint loss closes admission and retires pending packet");}
    {F x;x.ready();auto c=x.request();x.receive(c.mail);x.box.fail();check(x.box.executing(),"endpoint loss cannot revoke in-flight actor call");x.box.complete(c.mail.ticket);check(!x.box.executing() && !x.box.ready(),"endpoint failure remains after handler finishes");}
}
struct Engine {
    struct Resources {bool valid()const{return true;}};int observes=0,writes=0;
    b::Observation observe(const Resources&,bool){++observes;return {true,true,true,false,true,b::Form::base,2};}
    void equip(const Resources&,bool){++writes;}void event(const Resources&,bool,int){++writes;}
    std::uint32_t targetId(const Resources&,bool)const{return 0x862;}
    std::int64_t clock(){return 1;}void logStatus(int,std::uint64_t,const char*){}void log(const b::TransitionLog&){}void logEdge(const b::EdgeRecord&,std::uint64_t){}
};
void productionController(){
    F f;f.ready();Engine engine;b::Controller<Engine> controller{engine};const auto token=controller.begin({},2,.25f);f.key=controller.key();
    auto mail=f.request(2);check(engine.observes==0 && engine.writes==0,"post does no actor work");
    auto expired=f.box.expire(controller.key(),4);if(expired.expired)controller.dispatchFailure(expired.key);
    check(controller.state(token)==-2 && engine.observes==0 && engine.writes==0,"watchdog timeout uses real controller fallback without actor work");
    check(f.receive(mail.mail).decision==b::MailDecision::stale,"timed-out controller never gets late replay");
    const auto next=controller.begin({},5,.25f);f.key=controller.key();auto current=f.request(5);
    check(f.receive(current.mail).decision==b::MailDecision::execute,"later actual controller can be admitted");
    controller.service(current.mail.key,5,5000,99);f.box.complete(current.mail.ticket);
    check(controller.state(next)>0 && engine.observes==1 && engine.writes==0,"qualified receipt services production controller");
}
int main(){try{qualification();coalescing();timeouts();productionController();std::cout<<checks<<" blade mailbox checks passed (production mailbox/controller; no game)\n";return 0;}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
