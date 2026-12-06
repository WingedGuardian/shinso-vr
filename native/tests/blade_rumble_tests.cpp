#include "../src/blade_rumble.hpp"
#include <iostream>
#include <limits>
#include <stdexcept>
int main(){try{
    using namespace shinso::blade;
    RumbleInput v{true,true,.2f,1.f,3999.f,.3f,.3f};int calls=0;
    auto send=[&](float i,float d){if(i!=.3f || d!=.3f)throw std::runtime_error("melee values altered");++calls;};
    if(!rumble(v,send) || calls!=1)throw std::runtime_error("valid request missing");
    for(int mode=0;mode<12;++mode){auto bad=v;
        switch(mode){case 0:bad.enabled=false;break;case 1:bad.motion=false;break;
        case 2:bad.intensityModifier=0;break;case 3:bad.durationModifier=0;break;case 4:bad.scale=0;break;
        case 5:bad.intensity=0;break;case 6:bad.duration=0;break;case 7:bad.intensity=-1;break;
        case 8:bad.duration=std::numeric_limits<float>::infinity();break;
        case 9:bad.intensityModifier=std::numeric_limits<float>::quiet_NaN();break;
        case 10:bad.durationModifier=-1;break;case 11:bad.scale=std::numeric_limits<float>::quiet_NaN();break;}
        if(rumble(bad,send) || calls!=1)throw std::runtime_error("disabled/invalid request sent");
    }
    v.intensity=2;bool clamped=false;rumble(v,[&](float i,float d){clamped=i==1 && d==.3f;});
    if(!clamped)throw std::runtime_error("engine clamp");
    bool caught=false;try{rumble(v,[](float,float){throw std::runtime_error("engine");});}catch(...){caught=true;}
    if(!caught)throw std::runtime_error("boundary must catch engine exceptions");
    std::cout<<"15 rumble policy cases passed; hardware/runtime suppression not simulated\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what();return 1;}}
