#include "../src/release_log.hpp"
#include <iostream>
#include <cstdlib>
int main() {
    unsigned n=0;
    auto check=[&](bool expected,bool verbose,bool warning,const char* text){
        ++n;if(shinso::releaseLogKeep(verbose,warning,text)!=expected){std::cerr<<text<<'\n';std::exit(1);}
    };
    for(const char* text:{"BladeServiceEntry decision=game_thread guard_decision=game_thread",
            "BladeTriggerEdge pressed=true", "BladeHitRumble requested=true",
            "ProcessButoTick phase_log_failed=false status=ok phases=[status=ok targets=[]] deaths=[]",
            "ProcessButoPulseOwed cleanup_faults=0 status=ok targets=[]",
            "ButoLaneBlood status=ok targets=[]", "RegisteredNoops total=40",
            "ShikaiNearby issued=3", "ShikaiImpacts targets=[]"}) {
        check(false,false,false,text);check(true,true,false,text);check(true,false,true,text);
    }
    for(const char* text:{"BladeServiceEntry decision=wrong_thread", "BladeServiceEntry decision=worker_skip",
            "ProcessButoTick status=exception_no_replay", "ProcessButoTick status=ok phases=[status=invalidSource targets=[]]",
            "ProcessButoTick phase_log_failed=true status=ok", "ProcessButoPulseOwed cleanup_faults=1 status=ok",
            "ProcessButoPulseOwed cleanup_faults=2 status=ok",
            "ProcessButoTick status=invalidArgs", "BladeBeginPlanck generation=1",
            "BladePlanckGate success=false", "BladePlanckRestore pending_after=true",
            "ShinsoBladeSwap status=form_observed_collision_unknown", "BladeSession status=planck_reassert_failed",
            "UnknownFutureFailure status=bad", "Query supported=true", "Logging diagnostic=false"})check(true,false,false,text);
    std::cout<<n<<" release log policy checks passed\n";
}
