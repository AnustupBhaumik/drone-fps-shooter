#pragma once
#include <array>
#include <cmath>
#include <vector>
#include <random>
#include <string_view>

namespace sim {
constexpr float pi = 3.14159265358979323846f;
constexpr int droneCount = 5;
constexpr int magazineSize = 30;
constexpr int startingReserve = 150;
constexpr float grenadeRadius = 6.f;
constexpr float grenadeFuse = 3.0f;
constexpr float grenadeFlight = 1.05f;
constexpr float worldRadius = 72.f;
constexpr int forestTreeCount = 108;
constexpr int forestBushCount = 180;
struct Vec {
    float x=0, y=0, z=0;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y,z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x,y-b.y,z-b.z}; }
    Vec operator*(float s) const { return {x*s,y*s,z*s}; }
    Vec operator/(float s) const { return *this*(1.f/s); }
    Vec& operator+=(Vec b) { return *this=*this+b; }
};
inline float dot(Vec a, Vec b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline float length(Vec a) { return std::sqrt(dot(a,a)); }
inline Vec unit(Vec v) { float l=length(v); return l>1e-6f ? v/l : Vec{}; }
inline Vec mix(Vec a, Vec b, float t) { return a+(b-a)*t; }
inline Vec cross(Vec a, Vec b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
inline Vec horizontal(Vec v) { return {v.x,0,v.z}; }

enum class State { Dormant, Patrol, Approach, Attack, Strafe, Evade, Retreat, Crash, Down };
std::string_view name(State s);
enum class Effect { Smoke, Explosion, EnemyShot, PlayerShot, Hit, GroundImpact, GrenadeBlast };
struct Event { Effect type; Vec pos; Vec end{}; };
struct Tree { Vec pos; float radius, height, yaw; };
struct Bush { Vec pos; float height, yaw; };
struct Drone {
    int id=0, health=5;
    State state=State::Dormant;
    Vec pos{}, velocity{}, home{};
    float yaw=0, pitch=0, roll=0;
    float age=0, stateTime=0, shotTimer=0, smokeTimer=0;
    float spawnTime=0, phase=0;
    int strafeSign=1;
};
// A fictional, telegraphed game hazard: fixed destination, timed explosion.
struct Grenade {
    Vec origin, target, pos;
    float age=0;
};
struct Input { float forward=0, right=0; bool sprint=false, fire=false, reload=false; float yaw=0, pitch=0; };
struct Simulation {
    Vec player{0,1.68f,0};
    Vec aim{0,0,-1};
    std::array<Drone,droneCount> drones{};
    std::vector<Tree> trees;
    std::vector<Bush> bushes;
    std::vector<Event> events;
    std::vector<Grenade> grenades;
    int playerHealth=100, ammo=magazineSize, reserveAmmo=startingReserve;
    float reloadTimer=0, grenadeCooldown=7.f, damageFlash=0;
    bool defeated=false;
    float time=0, shotCooldown=0, lastHit=0, completionTime=-1;
    int shots=0, hits=0;
    bool finished=false;
    explicit Simulation(unsigned seed=74);
    void reset(unsigned seed=74);
    void step(float dt, const Input& input);
    bool shoot();
    void beginReload();
    bool launchGrenade(Vec from,Vec target);
    bool inDanger() const;
    int downCount() const;
    void transition(Drone& d, State s);
    // Nearest positive ray-sphere intersection, or -1.
    static float raySphere(Vec origin, Vec dir, Vec center, float radius);
private:
    std::mt19937 rng;
    float random(float a,float b);
    void movePlayer(float dt,const Input& in);
    void updateDrone(Drone& d,float dt);
    void updateGrenades(float dt);
    float treeRay(Vec start,Vec dir,float far) const;
};
}
