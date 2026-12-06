#include "../src/buto_policy.hpp"
#include <iostream>
#include <stdexcept>
#include <tuple>
#include <vector>
using namespace shinso::buto;
unsigned checks=0;
void check(bool pass,const char* name){++checks;if(!pass)throw std::runtime_error(name);}
void tiers() {
    for(auto [hp,level,want]:std::vector<std::tuple<float,unsigned,Tier>>{
        {399.f,29U,Tier::fodder},{400.f,29U,Tier::fighter},{1199.f,29U,Tier::fighter},{1200.f,29U,Tier::elite},
        {2999.f,29U,Tier::elite},{3000.f,29U,Tier::unbreakable},{1.f,30U,Tier::fighter},{1.f,79U,Tier::fighter},
        {1.f,80U,Tier::elite},{1.f,99U,Tier::elite},{1.f,100U,Tier::unbreakable},{3000.f,1U,Tier::unbreakable}})
        check(classify(hp,level,false,false,false)==want,"max-Health/level boundary selects stronger tier");
    check(classify(1,1,true,false,false)==Tier::elite,"giant Elite override");
    check(classify(1,1,false,true,false)==Tier::elite,"centurion Elite override");
    check(classify(1,1,false,false,true)==Tier::unbreakable,"dragon Unbreakable override");
    check(classify(3000,1,true,true,false)==Tier::unbreakable,"Elite race floor never demotes stronger stats");
}
Decision run(Contact& s,Tier tier,Posture posture,double time,bool block=false,float stamina=100,bool enable=true) {
    return decide(s,tier,posture,time,block,stamina,45,enable);
}
void gates() {
    Contact f;
    check(run(f,Tier::fodder,Posture::gettingUp,0).reaction==Reaction::knock,"Fodder knocked while getting up");
    dispatched(f,Reaction::knock,0);
    check(run(f,Tier::fodder,Posture::gettingUp,.1).reaction==Reaction::knock,"Fodder cannot get up");
    check(run(f,Tier::fodder,Posture::down,.2).reaction==Reaction::none,"already down not redundantly knocked");
    Contact fighter;
    check(run(fighter,Tier::fighter,Posture::standing,0).reaction==Reaction::knock,"Fighter first contact");
    dispatched(fighter,Reaction::knock,0);
    run(fighter,Tier::fighter,Posture::down,1);run(fighter,Tier::fighter,Posture::gettingUp,2);
    check(run(fighter,Tier::fighter,Posture::standing,3).reaction==Reaction::none,"standing gate starts on standing observation");
    check(run(fighter,Tier::fighter,Posture::standing,3.499).reaction==Reaction::none,"Fighter under .5 standing gate");
    check(run(fighter,Tier::fighter,Posture::standing,3.5).reaction==Reaction::knock,"Fighter inclusive .5 standing gate");
    Contact elite;
    check(run(elite,Tier::elite,Posture::standing,0).reaction==Reaction::heavyStagger,"Elite heavy first contact begins on first contact");
    dispatched(elite,Reaction::heavyStagger,0);
    check(run(elite,Tier::elite,Posture::standing,1.499).reaction==Reaction::none,"Elite grace less than1.5");
    auto d=run(elite,Tier::elite,Posture::standing,1.5);
    check(d.reaction==Reaction::knock,"Elite first knock at1.5");
    dispatched(elite,d.reaction,1.5);
    run(elite,Tier::elite,Posture::down,2);run(elite,Tier::elite,Posture::gettingUp,3);
    run(elite,Tier::elite,Posture::standing,4);
    check(run(elite,Tier::elite,Posture::standing,5.499).reaction==Reaction::none,"Elite under1.5 standing gate");
    check(run(elite,Tier::elite,Posture::standing,5.5).reaction==Reaction::knock,"Elite inclusive1.5 standing gate");
    Contact disabled;
    check(run(disabled,Tier::fighter,Posture::standing,0,false,100,false).reaction==Reaction::none,"abKnock is overall knock permission, not third-pulse timer");
}
void blockAndUnbreakable() {
    Contact f;auto d=run(f,Tier::fighter,Posture::standing,0,true);
    check(d.damage==22.5f && d.staminaDrain==22.5f && d.reaction==Reaction::none,"blocking halves damage and drains prevented amount");
    d=run(f,Tier::fighter,Posture::standing,.1,true,0);
    check(d.guardBreak && d.damage==45 && d.reaction==Reaction::knock,"exhausted stamina breaks on next pulse despite raw block");
    Contact e;run(e,Tier::elite,Posture::standing,0,true);
    check(run(e,Tier::elite,Posture::standing,.1,false).reaction==Reaction::heavyStagger,"Elite guard break respects grace with heavy stagger");
    run(e,Tier::elite,Posture::standing,1.4,true);
    check(run(e,Tier::elite,Posture::standing,1.5,false).reaction==Reaction::knock,"Elite guard break after grace knocks");
    Contact eliteBlock;
    check(run(eliteBlock,Tier::elite,Posture::standing,0,true).reaction==Reaction::shieldRecoil,"Elite blocking gives shield-hit recoil");
    Contact fodder;d=run(fodder,Tier::fodder,Posture::standing,0,true);
    check(d.damage==45 && d.staminaDrain==0 && !d.blocking && d.reaction==Reaction::knock,"Fodder ignores blocking");
    Contact u;d=run(u,Tier::unbreakable,Posture::standing,0);
    check(d.reaction==Reaction::heavyStagger,"Unbreakable heavy first");
    dispatched(u,d.reaction,0);
    check(run(u,Tier::unbreakable,Posture::standing,1.499).reaction==Reaction::none,"Unbreakable regular stagger throttle");
    d=run(u,Tier::unbreakable,Posture::standing,1.5);
    check(d.reaction==Reaction::regularStagger,"Unbreakable regular at1.5s");dispatched(u,d.reaction,1.5);
    d=run(u,Tier::unbreakable,Posture::standing,3,true);
    check(d.reaction==Reaction::shieldRecoil,"Unbreakable guard substitutes recoil");dispatched(u,d.reaction,3);
    check(run(u,Tier::unbreakable,Posture::standing,3.1,true).reaction==Reaction::none,"recoil not spammed10Hz");
    d=run(u,Tier::unbreakable,Posture::standing,3.2,false);
    check(d.reaction==Reaction::heavyStagger && d.guardBreak,"guard break produces heavy even after prior heavy");
    for(auto posture:{Posture::standing,Posture::gettingUp,Posture::down})
        for(bool block:{false,true})check(run(u,Tier::unbreakable,posture,3,block).reaction!=Reaction::knock,"Unbreakable never knocked in any posture/guard combination");
}
void facing() {
    check(facesCaster(0,0,0,0,10),"faces caster along Skyrim +Y");
    check(!facesCaster(0,0,0,0,-10),"back turned no block cue");
    check(facesCaster(0,0,0,8,5),"inside60degree cone");
    check(!facesCaster(0,0,0,9,5),"outside60degree cone");
    check(!facesCaster(0,0,0,0,0),"coincident position not guessed facing");
}
int main(){try{tiers();gates();blockAndUnbreakable();facing();}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}std::cout<<checks<<" Buto policy checks passed (pure model; no engine calls)\n";}
