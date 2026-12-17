#include "simulation.hpp"
#include <algorithm>
#include <limits>

namespace sim {
std::string_view name(State s) {
    static constexpr std::array<std::string_view,9> n{"Dormant","Patrol","Approach","Attack","Strafe","Evade","Retreat","Crash","Down"};
    return n[static_cast<int>(s)];
}
Simulation::Simulation(unsigned seed) { reset(seed); }
float Simulation::random(float a,float b) { return std::uniform_real_distribution<float>(a,b)(rng); }
void Simulation::reset(unsigned seed) {
    rng.seed(seed); player={0,1.68f,0}; aim={0,0,-1}; time=0; shotCooldown=0; lastHit=0;
    shots=hits=0; completionTime=-1; finished=false; events.clear(); trees.clear(); bushes.clear();
    grenades.clear(); playerHealth=100; ammo=magazineSize; reserveAmmo=startingReserve;
    reloadTimer=damageFlash=0; grenadeCooldown=7.f; defeated=false;
    // Denser woodland with a small clearing around the player spawn.
    // Separate seeded RNG keeps vegetation changes from perturbing drone AI.
    std::mt19937 forest(seed ^ 0x91C447u);
    auto plantRandom=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(forest);};
    auto plantPoint=[&](float inner,float outer){
        float a=plantRandom(0,2*pi),r=std::sqrt(plantRandom(inner*inner,outer*outer));
        return Vec{r*std::cos(a),0,r*std::sin(a)};
    };
    trees.reserve(forestTreeCount);
    for(int attempt=0;int(trees.size())<forestTreeCount && attempt<8000;++attempt) {
        Vec p=plantPoint(14.f,69.f);
        bool clear=true;
        for(const auto& t:trees) if(length(p-t.pos)<4.5f){clear=false;break;}
        if(clear)trees.push_back({p,plantRandom(.48f,.72f),plantRandom(5.5f,9.5f),plantRandom(0,2*pi)});
    }
    bushes.reserve(forestBushCount);
    for(int attempt=0;int(bushes.size())<forestBushCount && attempt<12000;++attempt){
        Vec p=plantPoint(10.f,69.f);
        bool clear=true;
        for(const auto& t:trees)if(length(p-t.pos)<t.radius+1.1f){clear=false;break;}
        if(!clear)continue;
        for(const auto& b:bushes)if(length(p-b.pos)<2.2f){clear=false;break;}
        if(clear)bushes.push_back({p,plantRandom(.55f,1.4f),plantRandom(0,2*pi)});
    }
    for(int i=0;i<droneCount;++i) {
        Drone d;
        d.id=i; d.spawnTime=2.f+12.f*i; d.phase=random(0,2*pi);
        float a=-pi/2+float(i)*1.19f+.25f;
        d.home={36*std::cos(a),8.f+float(i%3)*1.8f,36*std::sin(a)};
        d.pos=d.home; d.strafeSign=i%2 ? -1:1; drones[i]=d;
    }
}
void Simulation::transition(Drone& d, State s) {
    d.state=s; d.stateTime=0;
    if(s==State::Attack) d.shotTimer=random(.55f,1.15f);
    if(s==State::Strafe) d.strafeSign*= -1;
    if(s==State::Crash) {
        d.velocity.y=std::min(d.velocity.y,0.f)-2.f;
        events.push_back({Effect::Explosion,d.pos});
    }
}
int Simulation::downCount() const {
    return int(std::count_if(drones.begin(),drones.end(),[](const Drone& d){return d.state==State::Down;}));
}
float Simulation::raySphere(Vec origin,Vec dir,Vec center,float radius) {
    Vec oc=origin-center; float a=dot(dir,dir);
    if(a<1e-8f) return -1;
    float b=dot(oc,dir), c=dot(oc,oc)-radius*radius, disc=b*b-a*c;
    if(disc<0) return -1;
    float r=std::sqrt(disc), t=(-b-r)/a;
    if(t<0) t=(-b+r)/a;
    return t>=0?t:-1;
}
float Simulation::treeRay(Vec start,Vec dir,float far) const {
    // Vertical cylinder tests, including top/bottom caps.
    for(const Tree& t:trees) {
        Vec p=start-t.pos;
        float a=dir.x*dir.x+dir.z*dir.z, b=p.x*dir.x+p.z*dir.z;
        float c=p.x*p.x+p.z*p.z-t.radius*t.radius;
        if(a>1e-7f){
            float disc=b*b-a*c;
            if(disc>=0){
                for(float h:{(-b-std::sqrt(disc))/a,(-b+std::sqrt(disc))/a}){
                    float y=p.y+h*dir.y;
                    if(h>=0 && h<far && y>=0 && y<=t.height*.65f) far=h;
                }
            }
        }
        if(std::abs(dir.y)>1e-7f) for(float y:{0.f,t.height*.65f}){
            float h=(y-p.y)/dir.y; Vec radial=horizontal(p+dir*h);
            if(h>=0&&h<far&&dot(radial,radial)<=t.radius*t.radius) far=h;
        }
    }
    return far;
}
void Simulation::movePlayer(float dt,const Input& in) {
    aim=unit({std::cos(in.pitch)*std::sin(in.yaw),std::sin(in.pitch),-std::cos(in.pitch)*std::cos(in.yaw)});
    Vec f=unit(horizontal(aim)), r=unit(cross(f,{0,1,0}));
    Vec delta=f*in.forward+r*in.right;
    if(length(delta)>1) delta=unit(delta);
    player+=delta*(in.sprint?7.3f:4.5f)*dt;
    for(const Tree& t:trees){
        Vec d=horizontal(player-t.pos); float l=length(d), minDist=t.radius+.38f;
        if(l<minDist) { if(l<1e-5f)d={1,0,0}; player+=unit(d)*(minDist-l); }
    }
    Vec p=horizontal(player);
    if(length(p)>worldRadius-2) {p=unit(p)*(worldRadius-2);player.x=p.x;player.z=p.z;}
    player.y=1.68f;
}
bool Simulation::shoot(){
    if(finished||defeated||shotCooldown>0||reloadTimer>0) return false;
    if(ammo==0){beginReload();return false;}
    --ammo;shotCooldown=.19f; ++shots;
    float nearest=treeRay(player,aim,110.f);
    if(aim.y<-.0001f) nearest=std::min(nearest,-player.y/aim.y);
    Drone* target=nullptr;
    for(auto& d:drones){
        if(d.state==State::Dormant||d.state==State::Crash||d.state==State::Down) continue;
        float t=raySphere(player,aim,d.pos,1.35f);
        if(t>=0&&t<nearest){nearest=t; target=&d;}
    }
    Vec impact=player+aim*nearest;
    // The renderer computes the visible muzzle from the viewmodel transform;
    // the simulation retains the eye-ray origin and authoritative impact.
    events.push_back({Effect::PlayerShot,player,impact});
    if(!target) return false;
    ++hits; lastHit=.18f; --target->health;
    events.push_back({Effect::Hit,impact});
    if(target->health==0) transition(*target,State::Crash);
    else if(target->health==1) transition(*target,State::Retreat);
    else if(target->state!=State::Retreat) transition(*target,State::Evade);
    return true;
}
void Simulation::beginReload(){
    if(!finished&&!defeated&&reloadTimer<=0&&ammo<magazineSize&&reserveAmmo>0)reloadTimer=1.5f;
}
bool Simulation::launchGrenade(Vec from,Vec target){
    if(finished||defeated||grenadeCooldown>0||!grenades.empty())return false;
    target.y=.12f;
    Vec h=horizontal(target);
    if(length(h)>worldRadius-4){h=unit(h)*(worldRadius-4);target.x=h.x;target.z=h.z;}
    grenades.push_back({from,target,from,0});
    grenadeCooldown=random(8.f,11.f);
    return true;
}
bool Simulation::inDanger() const {
    for(const auto& g:grenades) if(length(horizontal(player-g.target))<=grenadeRadius)return true;
    return false;
}
void Simulation::updateGrenades(float dt){
    for(auto& g:grenades){
        g.age+=dt;
        float t=std::clamp(g.age/grenadeFlight,0.f,1.f);
        g.pos=mix(g.origin,g.target,t);
        g.pos.y+=3.2f*4.f*t*(1.f-t);
        if(g.age>=grenadeFuse){
            events.push_back({Effect::GrenadeBlast,g.target});
            float distance=length(horizontal(player-g.target));
            if(distance<=grenadeRadius){
                // Gameplay damage only: severe at impact, decreasing to 30 at the edge.
                int damage=int(std::round(75.f-45.f*distance/grenadeRadius));
                playerHealth=std::max(0,playerHealth-damage);damageFlash=.6f;
                if(playerHealth==0) defeated=true;
            }
        }
    }
    grenades.erase(std::remove_if(grenades.begin(),grenades.end(),[](const Grenade& g){return g.age>=grenadeFuse;}),grenades.end());
}
void Simulation::step(float dt,const Input& in) {
    events.clear();
    if(finished||defeated) return;
    dt=std::clamp(dt,0.f,.05f);
    time+=dt; shotCooldown=std::max(0.f,shotCooldown-dt); lastHit=std::max(0.f,lastHit-dt);
    damageFlash=std::max(0.f,damageFlash-dt);
    grenadeCooldown=std::max(0.f,grenadeCooldown-dt);
    if(reloadTimer>0){
        reloadTimer=std::max(0.f,reloadTimer-dt);
        if(reloadTimer==0){int n=std::min(magazineSize-ammo,reserveAmmo);ammo+=n;reserveAmmo-=n;}
    }
    movePlayer(dt,in);
    if(in.reload)beginReload();
    if(in.fire)shoot();
    updateGrenades(dt);
    if(defeated)return;
    for(auto& d:drones) updateDrone(d,dt);
    if(downCount()==droneCount && grenades.empty()){
        if(completionTime<0) completionTime=time;
        if(time-completionTime>3.f) finished=true;
    }
}
void Simulation::updateDrone(Drone& d,float dt){
    if(d.state==State::Dormant){
        if(time>=d.spawnTime) transition(d,State::Patrol);
        else return;
    }
    if(d.state==State::Down) return;
    d.stateTime+=dt; d.age+=dt;
    if(d.health<=2){
        d.smokeTimer-=dt;
        if(d.smokeTimer<=0){events.push_back({Effect::Smoke,d.pos+Vec{0,.1f,0}});d.smokeTimer=.14f;}
    }
    if(d.state==State::Crash){
        d.velocity.y-=9.81f*dt; d.pos+=d.velocity*dt;
        d.roll+=dt*2.4f;d.pitch+=dt*1.4f;d.yaw+=dt*.7f;
        if(d.pos.y<=.35f){d.pos.y=.35f;d.velocity={};events.push_back({Effect::GroundImpact,d.pos});transition(d,State::Down);}
        return;
    }
    Vec toPlayer=player-d.pos, planar=horizontal(toPlayer);
    float dist=length(planar);
    Vec radial=unit(planar); if(length(radial)<.01f) radial={1,0,0};
    Vec side=cross(radial,{0,1,0})*float(d.strafeSign);
    float wave=d.age+d.phase, alt=7.6f+1.3f*std::sin(wave*1.15f);
    Vec desired=d.pos; float speed=6.f;
    switch(d.state){
    case State::Patrol:
        desired=d.home+Vec{6*std::sin(.65f*wave),1.1f*std::sin(1.37f*wave),5*std::cos(.52f*wave)};
        speed=5.f;
        if(d.stateTime>3.f || dist<24) transition(d,State::Approach);
        break;
    case State::Approach:
        desired=player-radial*15.f+Vec{0,alt-player.y,0}+side*2.f*std::sin(wave);
        speed=8.2f;
        if(dist<17.5f && std::abs(d.pos.y-alt)<3.f) transition(d,State::Attack);
        break;
    case State::Attack:
        desired=player-radial*15.f+side*2.2f*std::sin(wave*1.6f)+Vec{0,alt-player.y,0};
        speed=6.f;
        d.shotTimer-=dt;
        if(d.shotTimer<=0){
            Vec target=player+Vec{random(-.35f,.35f),random(-.2f,.25f),random(-.35f,.35f)};
            Vec direction=unit(target-d.pos);
            float len=treeRay(d.pos,direction,length(target-d.pos));
            events.push_back({Effect::EnemyShot,d.pos,d.pos+direction*len});
            d.shotTimer=random(1.1f,2.4f);
        }
        if(d.stateTime>.65f&&dist<25.f&&grenadeCooldown<=0&&grenades.empty())
            launchGrenade(d.pos,player);
        if(dist>25.f) transition(d,State::Approach);
        else if(d.stateTime>3.8f) transition(d,State::Strafe);
        break;
    case State::Strafe:
        desired=d.pos+side*9.f+radial*(dist-15.f)*.7f;
        desired.y=alt+1.3f*std::sin(wave*1.9f);speed=8.f;
        if(d.stateTime>2.4f) transition(d,State::Attack);
        break;
    case State::Evade:
        desired=d.pos+side*9.f-radial*5.f;
        desired.y=alt+2.8f+1.2f*std::sin(wave*3.2f); speed=10.8f;
        if(d.stateTime>1.2f) transition(d,State::Attack);
        break;
    case State::Retreat:
        desired=player-radial*27.f+side*3.f*std::sin(wave)+Vec{0,11.5f-player.y,0};speed=9.f;
        if(d.stateTime>3.0f || dist>29) transition(d,State::Approach);
        break;
    default: break;
    }
    desired.y=std::clamp(desired.y,4.7f,17.f);
    Vec h=horizontal(desired);
    if(length(h)>worldRadius-4){Vec p=unit(h)*(worldRadius-4);desired.x=p.x;desired.z=p.z;}
    Vec displacement=desired-d.pos;
    Vec velocity=unit(displacement)*std::min(speed,length(displacement)*2.1f);
    // A modest separation correction avoids stacking.
    for(const Drone& other:drones) {
        if(other.id==d.id||other.state==State::Dormant||other.state==State::Down||other.state==State::Crash) continue;
        Vec apart=d.pos-other.pos;float l=length(apart);
        if(l>.01f && l<3.6f) velocity+=unit(apart)*(3.6f-l)*3.f;
    }
    if(length(velocity)>speed) velocity=unit(velocity)*speed;
    d.velocity=mix(d.velocity,velocity,1-std::exp(-3.8f*dt));d.pos+=d.velocity*dt;
    d.pos.y=std::clamp(d.pos.y,4.f,18.f);
    // Face the player. Mesh's local forward is -Z.
    float targetYaw=std::atan2(-toPlayer.x,-toPlayer.z);
    float diff=std::remainder(targetYaw-d.yaw,2*pi);
    d.yaw+=diff*(1-std::exp(-6.f*dt));
    float bank=std::clamp(dot(d.velocity,side)*.035f,-.3f,.3f)*float(d.strafeSign);
    d.roll+=(bank-d.roll)*(1-std::exp(-5.f*dt));
    d.pitch+=(-.07f*std::sin(wave*1.6f)-d.pitch)*(1-std::exp(-4.f*dt));
}
}
