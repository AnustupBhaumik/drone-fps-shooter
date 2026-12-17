#pragma once
#include "simulation.hpp"
#include <memory>
#include <string>

class Renderer {
public:
    Renderer(const std::string& root,const std::string& assetsDir,bool enableBloom=true);
    ~Renderer();
    Renderer(const Renderer&)=delete;
    Renderer& operator=(const Renderer&)=delete;
    void resize(int w,int h);
    void resetEffects();
    void processEvents(const sim::Simulation& simulation);
    void update(float dt);
    void draw(const sim::Simulation& simulation,int setting,float fps,bool captured,bool showHud);
private:
    struct Impl;
    std::unique_ptr<Impl> p;
};
