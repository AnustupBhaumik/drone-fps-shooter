#include "gl_loader.hpp"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "renderer.hpp"
#include "simulation.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

struct Controls{
    bool captured=false,mouseFirst=true,showHud=true,suppressFire=false;
    float yaw=0,pitch=0;
    double lastX=0,lastY=0;
    int setting=0;
    std::array<bool,GLFW_KEY_LAST+1> previous{};
};
void capture(GLFWwindow* window,Controls& c,bool enabled){
    c.captured=enabled;c.mouseFirst=true;
    glfwSetInputMode(window,GLFW_CURSOR,enabled?GLFW_CURSOR_DISABLED:GLFW_CURSOR_NORMAL);
    if(glfwRawMouseMotionSupported())glfwSetInputMode(window,GLFW_RAW_MOUSE_MOTION,enabled?GLFW_TRUE:GLFW_FALSE);
}
void mouse(GLFWwindow* window,double x,double y){
    auto* c=static_cast<Controls*>(glfwGetWindowUserPointer(window));
    if(!c||!c->captured)return;
    if(c->mouseFirst){c->lastX=x;c->lastY=y;c->mouseFirst=false;return;}
    c->yaw+=float(x-c->lastX)*.0023f;c->pitch-=float(y-c->lastY)*.0023f;
    c->pitch=std::clamp(c->pitch,-1.52f,1.52f);
    c->yaw=std::remainder(c->yaw,2*sim::pi);
    c->lastX=x;c->lastY=y;
}
bool held(GLFWwindow* w,int key){return glfwGetKey(w,key)==GLFW_PRESS;}
bool pressed(GLFWwindow* w,Controls& c,int key){
    bool now=held(w,key),edge=now&&!c.previous[key];c.previous[key]=now;return edge;
}
int main(int argc,char** argv){
    std::string root=PROJECT_ROOT,assets=(std::filesystem::path(root)/"assets").string();
    int w=1280,h=720,setting=0;bool vsync=true,enableBloom=true;
    try{
        for(int i=1;i<argc;i++){
            std::string arg=argv[i];
            auto value=[&](){if(i+1>=argc)throw std::runtime_error("Missing value for "+arg);return std::string(argv[++i]);};
            if(arg=="--assets")assets=value();
            else if(arg=="--width")w=std::max(640,std::stoi(value()));
            else if(arg=="--height")h=std::max(360,std::stoi(value()));
            else if(arg=="--setting"){auto mode=value();if(mode=="morning")setting=0;else if(mode=="evening")setting=1;else if(mode=="night")setting=2;else throw std::runtime_error("Unknown setting");}
            else if(arg=="--uncapped")vsync=false;
            else if(arg=="--no-bloom")enableBloom=false;
            else if(arg=="--help"){
                std::cout<<"Usage: drone_fps [--assets PATH] [--width 1280] [--height 720] [--setting morning|evening|night] [--uncapped] [--no-bloom]\n";return 0;
            }else throw std::runtime_error("Unknown option: "+arg);
        }
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
    glfwSetErrorCallback([](int code,const char* message){std::cerr<<"GLFW "<<code<<": "<<message<<"\n";});
    if(!glfwInit())return 1;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3);
    glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
#ifdef __APPLE__
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT,GLFW_TRUE);
#endif
    glfwWindowHint(GLFW_SAMPLES,0); // no MSAA by default; keep integrated graphics load low
    GLFWwindow* window=glfwCreateWindow(w,h,"Drone FPS | graphics simulation",nullptr,nullptr);
    if(!window){glfwTerminate();return 1;}
    glfwMakeContextCurrent(window);
    if(!loadGameGL(reinterpret_cast<GameGLLoadProc>(glfwGetProcAddress)) || !GLAD_GL_VERSION_3_3){
        std::cerr<<"GLAD failed to load OpenGL 3.3.\n";glfwDestroyWindow(window);glfwTerminate();return 1;
    }
    glfwSwapInterval(vsync?1:0);
    std::cout<<"GPU: "<<glGetString(GL_RENDERER)<<" | OpenGL: "<<glGetString(GL_VERSION)<<"\n";
    int result=0;
    try{
        Controls c;c.setting=setting;
        glfwSetWindowUserPointer(window,&c);glfwSetCursorPosCallback(window,mouse);
        Renderer renderer(root,assets,enableBloom);
        sim::Simulation simulation;
        const double fixed=1.0/120.0;
        double last=glfwGetTime(),accumulator=0,fpsClock=0;int frames=0;
        float fps=0;
        while(!glfwWindowShouldClose(window)){
            glfwPollEvents();
            double now=glfwGetTime(),frameDt=std::clamp(now-last,0.0,.10);last=now;
            int fbw,fbh;glfwGetFramebufferSize(window,&fbw,&fbh);
            if(fbw==0||fbh==0){glfwWaitEventsTimeout(.1);continue;}
            bool lmb=glfwGetMouseButton(window,GLFW_MOUSE_BUTTON_LEFT)==GLFW_PRESS;
            if(pressed(window,c,GLFW_KEY_Q)){glfwSetWindowShouldClose(window,true);continue;}
            if(pressed(window,c,GLFW_KEY_ESCAPE))capture(window,c,false);
            if(pressed(window,c,GLFW_KEY_1))c.setting=0;
            if(pressed(window,c,GLFW_KEY_2))c.setting=1;
            if(pressed(window,c,GLFW_KEY_3))c.setting=2;
            if(pressed(window,c,GLFW_KEY_F1))c.showHud=!c.showHud;
            if(pressed(window,c,GLFW_KEY_F5)){
                simulation.reset();renderer.resetEffects();c.yaw=c.pitch=0;c.mouseFirst=true;
                c.suppressFire=true;capture(window,c,true);accumulator=0;
            }
            if(c.captured && !glfwGetWindowAttrib(window,GLFW_FOCUSED)) capture(window,c,false);
            if(!c.captured && lmb && !simulation.finished && !simulation.defeated && glfwGetWindowAttrib(window,GLFW_FOCUSED)){
                capture(window,c,true);c.suppressFire=true;accumulator=0;
            }
            if(!lmb)c.suppressFire=false;
            if(c.captured&&!simulation.finished&&!simulation.defeated){
                sim::Input input;
                input.forward=float(held(window,GLFW_KEY_W))-float(held(window,GLFW_KEY_S));
                input.right=float(held(window,GLFW_KEY_D))-float(held(window,GLFW_KEY_A));
                input.sprint=held(window,GLFW_KEY_LEFT_SHIFT);
                input.fire=lmb&&!c.suppressFire;input.reload=held(window,GLFW_KEY_R);input.yaw=c.yaw;input.pitch=c.pitch;
                accumulator+=frameDt;
                while(accumulator>=fixed){
                    simulation.step(float(fixed),input);
                    renderer.processEvents(simulation);
                    renderer.update(float(fixed));
                    accumulator-=fixed;
                    if(simulation.finished||simulation.defeated){capture(window,c,false);break;}
                }
            }else {
                accumulator=0;
                // Let the final explosion and smoke finish behind the result overlay.
                if(simulation.defeated||simulation.finished)renderer.update(float(frameDt));
            }
            renderer.resize(fbw,fbh);
            renderer.draw(simulation,c.setting,fps,c.captured,c.showHud);
            glfwSwapBuffers(window);
            fpsClock+=frameDt;++frames;
            if(fpsClock>=.5){fps=float(frames/fpsClock);fpsClock=0;frames=0;}
        }
        glfwSetWindowUserPointer(window,nullptr);
    }catch(const std::exception& e){std::cerr<<"Error: "<<e.what()<<"\n";result=1;}
    glfwDestroyWindow(window);glfwTerminate();return result;
}
