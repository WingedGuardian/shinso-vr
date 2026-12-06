#include "../src/blade_window.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
namespace b=shinso::blade;
int checks=0;
void check(bool ok,const char* text){++checks;if(!ok)throw std::runtime_error(text);}
std::int64_t stamp(){LARGE_INTEGER q{};QueryPerformanceCounter(&q);return q.QuadPart;}
double secs(std::int64_t q){LARGE_INTEGER f{};QueryPerformanceFrequency(&f);return static_cast<double>(q)/static_cast<double>(f.QuadPart);}
void pump(){MSG message{};while(PeekMessageA(&message,nullptr,0,0,PM_REMOVE)){TranslateMessage(&message);DispatchMessageA(&message);}}
struct Harness {
    b::Mailbox box;const DWORD main=GetCurrentThreadId();b::Key key{1,4,2};
    unsigned engineMain=main;int received=0,executed=0,reentrant=0,stale=0,probePassed=0;
    DWORD serviceThread=0,posterThread=0;std::int64_t lastPosted=0,lastReceived=0;
    std::int64_t probePosted=0,probeReceived=0;
    bool nest=false; b::WindowEndpoint endpoint;
    explicit Harness(const char* name):endpoint(receive,this,name){}
    static LRESULT receive(void* context,HWND window,UINT message,WPARAM w,LPARAM l)noexcept {
        auto& h=*static_cast<Harness*>(context);
        if(message==b::probeMessage || message==b::serviceMessage) {
            auto r=h.box.receive(message==b::probeMessage?b::MailKind::probe:b::MailKind::service,static_cast<std::uint64_t>(w),static_cast<std::uint64_t>(l),h.key,GetCurrentThreadId(),GetWindowThreadProcessId(window,nullptr),h.main,h.engineMain);
            ++h.received;
            if(r.decision==b::MailDecision::probePassed){++h.probePassed;h.probePosted=r.mail.postedQpc;h.probeReceived=stamp();}
            if(r.decision==b::MailDecision::reentrant)++h.reentrant;
            if(r.decision==b::MailDecision::stale)++h.stale;
            if(r.decision==b::MailDecision::execute){
                ++h.executed;h.serviceThread=GetCurrentThreadId();h.posterThread=r.mail.posterThread;
                h.lastPosted=r.mail.postedQpc;h.lastReceived=stamp();
                // Test only: force nested delivery to our own invisible window.
                if(h.nest)SendMessageA(window,message,w,l);
                h.box.complete(r.mail.ticket);
            }
            return 0;
        }
        if(message==WM_NCDESTROY)h.box.fail();
        return DefWindowProcA(window,message,w,l);
    }
    b::PostResult post(const b::Mail& m){return endpoint.post(m);}
    void bootstrap(){check(endpoint.create(main).accepted,"create owned message-only window");check(endpoint.owner()==main,"Windows reports actual owner thread");check(!IsWindowVisible(endpoint.handle()),"window is invisible");check(box.bind(main,endpoint.owner(),main),"bind actual owner");auto q=stamp();check(box.probe(main,secs(q),q,main,[&](const auto& m){return post(m);}).decision==b::MailDecision::posted,"real probe posted");check(!box.ready(),"queued probe not admitted");pump();check(box.ready() && probePassed==1,"actual pump receives probe on creating thread");}
    b::MailResult request(){auto q=stamp();return box.request(key,secs(q),q,GetCurrentThreadId(),[&](const auto& m){return post(m);});}
};
int main(){try{
    Harness h{"ShinsoNative.Offline.Window52"};
    check(!h.endpoint.create(h.main+1).accepted,"wrong-thread bootstrap rejected before USER32 creation");h.bootstrap();
    check(h.request().decision==b::MailDecision::posted,"service posted");pump();check(h.executed==1 && h.serviceThread==h.main,"service executes on actual owner");
    std::atomic_int posts=0;std::thread worker([&]{for(int i=0;i<1000;++i)if(h.request().decision==b::MailDecision::posted)++posts;});worker.join();
    check(posts==1,"worker burst coalesces before pump");check(h.executed==1,"PostMessage never executes inline on worker");pump();
    check(h.executed==2 && h.serviceThread==h.main && h.posterThread!=h.main,"worker post delivered to main owner only");
    check(h.lastReceived>=h.lastPosted && h.lastPosted>0,"real receipt latency has valid QPC pair");
    const auto workerPoster=h.posterThread,workerService=h.serviceThread;const auto workerPosted=h.lastPosted,workerReceived=h.lastReceived;
    h.nest=true;h.request();pump();h.nest=false;check(h.executed==3 && h.reentrant==1,"actual nested Win32 callback cannot reenter service");
    auto old=h.request();++h.key.epoch;pump();check(h.executed==3 && h.stale==1,"epoch changed before actual delivery rejects packet");
    auto late=h.request();auto expired=h.box.expire(h.key,late.mail.postedSec+2);check(expired.expired,"undelivered actual packet expires using injected deadline");pump();check(h.executed==3 && h.stale==2,"late OS delivery after timeout cannot replay");
    check(old.mail.ticket!=late.mail.ticket,"wire ticket uniqueness");
    b::PostResult wrongClose;std::thread other([&]{wrongClose=h.endpoint.close();});other.join();check(!wrongClose.accepted && h.endpoint.handle(),"worker cannot destroy owner-thread endpoint");
    check(h.endpoint.close().accepted && !h.endpoint.handle(),"owner teardown removes invisible endpoint");
    check(!h.endpoint.post(late.mail).accepted,"closed endpoint post fails instead of queuing elsewhere");
    check(!h.box.ready(),"window destruction closes admission");
    Harness bad{"ShinsoNative.Offline.Bad52"};check(bad.endpoint.create(bad.main).accepted && bad.box.bind(bad.main,bad.main,bad.main),"second isolated proof fixture bootstrap");
    auto q=stamp();bad.box.probe(bad.main,secs(q),q,bad.main,[&](const auto& m){return bad.post(m);});bad.engineMain=bad.main+1;pump();
    check(!bad.box.ready() && bad.executed==0,"actual callback with wrong published Main refuses qualification");check(bad.endpoint.close().accepted,"failed proof endpoint cleanup");
    std::cout<<checks<<" real Win32 message-only delivery checks passed; no Skyrim, visible window, focus or input action\n";
    std::cout<<"owner_thread="<<h.main<<" service_thread="<<workerService<<" worker_poster_thread="<<workerPoster<<" worker_posted_qpc="<<workerPosted<<" worker_received_qpc="<<workerReceived<<" probe_posted_qpc="<<h.probePosted<<" probe_received_qpc="<<h.probeReceived<<"\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}}
