#include "../src/rumble_mail.hpp"
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
#include <stdexcept>
int checks=0;
void check(bool v,const char* s){++checks;if(!v)throw std::runtime_error(s);}
int main(){try{
    using namespace shinso::blade;RumbleMail m;
    check(!m.take(true,1),"empty");check(!m.post({0,1,1,1,1}),"no session");check(!m.post({1,0,1,1,1}),"no stamp");
    check(!m.post({1,1,std::numeric_limits<double>::quiet_NaN(),1,1}),"invalid clock");
    check(m.post({1,1,1,10,77}),"worker enqueue");check(!m.take(false,1.1),"worker cannot consume");
    auto r=m.take(true,1.1);check(r && r->token==1 && r->qpc==10 && r->thread==77,"Main receives original identity/time");
    check(!m.take(true,1.11),"no replay");m.post({1,1,2,20,77});check(!m.take(true,2.251),"late feedback dropped");
    m.post({1,1,3,30,77});check(!m.take(true,2.9),"clock reversal dropped");
    m.post({1,1,4,40,77});m.post({2,2,4.01,41,78});check(!m.post({1,1,4.02,42,77}),"old extension cannot replace newer");
    r=m.take(true,4.1);check(r && r->token==2,"newest generation retained");
    m.post({2,2,5,50,77});m.clear();check(!m.take(true,5.1),"load/reset drops request");
    m.post({3,3,6,60,77});check(m.take(true,6.25).has_value(),"bounded endpoint allowed");
    std::vector<std::thread> threads;for(int j=0;j<4;++j)threads.emplace_back([&,j]{for(int i=0;i<100;++i)m.post({4,4,7+i*.0001,70,static_cast<unsigned>(j)});});
    for(auto& t:threads)t.join();r=m.take(true,7.1);check(r && r->seconds==7.0099,"concurrent coalescing retains latest timestamp");
    check(!m.take(true,7.11),"concurrent burst delivered at most once");
    std::cout<<checks<<" rumble delivery policy checks passed (owned memory, no engine)\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
