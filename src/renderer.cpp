#include "renderer.hpp"
#include "gl_loader.hpp"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <assimp/material.h>
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <initializer_list>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {
using glm::vec2;using glm::vec3;using glm::vec4;using glm::mat4;
namespace fs=std::filesystem;
vec3 v(sim::Vec a){return {a.x,a.y,a.z};}
mat4 T(vec3 p){return glm::translate(mat4(1),p);}
mat4 S(vec3 s){return glm::scale(mat4(1),s);}
mat4 R(float a,vec3 axis){return glm::rotate(mat4(1),a,axis);}
std::string read(const fs::path& path){
    std::ifstream f(path);if(!f)throw std::runtime_error("Cannot read "+path.string());
    std::ostringstream o;o<<f.rdbuf();return o.str();
}
class Shader {
    GLuint id=0;
    mutable std::unordered_map<std::string,GLint> locations;
    static GLuint compile(GLenum type,const std::string& src){
        GLuint sh=glCreateShader(type);const char* p=src.c_str();glShaderSource(sh,1,&p,nullptr);glCompileShader(sh);
        GLint ok;glGetShaderiv(sh,GL_COMPILE_STATUS,&ok);
        if(!ok){char log[4096];glGetShaderInfoLog(sh,4096,nullptr,log);glDeleteShader(sh);throw std::runtime_error(log);}
        return sh;
    }
public:
    Shader(const fs::path& vertex,const fs::path& frag){
        GLuint vs=compile(GL_VERTEX_SHADER,read(vertex)),ps=compile(GL_FRAGMENT_SHADER,read(frag));
        id=glCreateProgram();glAttachShader(id,vs);glAttachShader(id,ps);glLinkProgram(id);
        glDeleteShader(vs);glDeleteShader(ps);GLint ok;glGetProgramiv(id,GL_LINK_STATUS,&ok);
        if(!ok){char log[4096];glGetProgramInfoLog(id,4096,nullptr,log);glDeleteProgram(id);throw std::runtime_error(log);}
    }
    ~Shader(){glDeleteProgram(id);}
    void use()const{glUseProgram(id);}
    GLint loc(const char* n)const{auto it=locations.find(n);if(it!=locations.end())return it->second;return locations.emplace(n,glGetUniformLocation(id,n)).first->second;}
    void set(const char* n,int x)const{glUniform1i(loc(n),x);}
    void set(const char* n,float x)const{glUniform1f(loc(n),x);}
    void set(const char* n,vec3 x)const{glUniform3fv(loc(n),1,glm::value_ptr(x));}
    void set(const char* n,mat4 x)const{glUniformMatrix4fv(loc(n),1,GL_FALSE,glm::value_ptr(x));}
};
// Half-resolution separable bloom, with the HUD drawn after composition.
// On an incomplete framebuffer the renderer can continue directly to screen.
class Bloom {
    Shader extract,blur,composite;
    GLuint sceneFbo=0,sceneColor=0,sceneDepth=0;
    GLuint pingFbo[2]={0,0},pingColor[2]={0,0};
    int width=0,height=0,smallW=0,smallH=0;
    bool complete=false;
    static void colorTexture(GLuint& tex,int w,int h){
        glGenTextures(1,&tex);glBindTexture(GL_TEXTURE_2D,tex);
        glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA16F,w,h,0,GL_RGBA,GL_FLOAT,nullptr);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    }
    void release(){
        glDeleteFramebuffers(1,&sceneFbo);glDeleteRenderbuffers(1,&sceneDepth);
        glDeleteTextures(1,&sceneColor);glDeleteFramebuffers(2,pingFbo);glDeleteTextures(2,pingColor);
        sceneFbo=sceneColor=sceneDepth=0;
        pingFbo[0]=pingFbo[1]=pingColor[0]=pingColor[1]=0;complete=false;
    }
    static void bindColor(GLuint t,int unit=0){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,t);}
    void allocate(int w,int h){
        release();width=w;height=h;smallW=std::max(1,(w+1)/2);smallH=std::max(1,(h+1)/2);
        glActiveTexture(GL_TEXTURE0);
        glGenFramebuffers(1,&sceneFbo);glBindFramebuffer(GL_FRAMEBUFFER,sceneFbo);
        colorTexture(sceneColor,w,h);
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,sceneColor,0);
        glGenRenderbuffers(1,&sceneDepth);glBindRenderbuffer(GL_RENDERBUFFER,sceneDepth);
        glRenderbufferStorage(GL_RENDERBUFFER,GL_DEPTH_COMPONENT24,w,h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER,GL_DEPTH_ATTACHMENT,GL_RENDERBUFFER,sceneDepth);
        complete=glCheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        glGenFramebuffers(2,pingFbo);
        for(int i=0;i<2;++i){
            glBindFramebuffer(GL_FRAMEBUFFER,pingFbo[i]);colorTexture(pingColor[i],smallW,smallH);
            glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,pingColor[i],0);
            if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE)complete=false;
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);glBindRenderbuffer(GL_RENDERBUFFER,0);
        if(!complete){std::cerr<<"Bloom framebuffer unavailable; rendering without bloom.\n";release();}
    }
public:
    explicit Bloom(const fs::path& shaders):
        extract(shaders/"sky.vert",shaders/"bloom_extract.frag"),
        blur(shaders/"sky.vert",shaders/"bloom_blur.frag"),
        composite(shaders/"sky.vert",shaders/"bloom_composite.frag"){}
    ~Bloom(){release();}
    bool begin(int w,int h){
        if(w!=width||h!=height)allocate(w,h);
        glBindFramebuffer(GL_FRAMEBUFFER,complete?sceneFbo:0);
        return complete;
    }
    void finish(GLuint fullscreenVAO){
        glDisable(GL_DEPTH_TEST);glDisable(GL_BLEND);glDepthMask(GL_FALSE);
        glBindVertexArray(fullscreenVAO);glViewport(0,0,smallW,smallH);
        glBindFramebuffer(GL_FRAMEBUFFER,pingFbo[0]);extract.use();extract.set("uScene",0);
        bindColor(sceneColor);glDrawArrays(GL_TRIANGLES,0,3);
        blur.use();blur.set("uImage",0);
        int source=0;
        for(int pass=0;pass<4;++pass){
            int target=1-source;
            glBindFramebuffer(GL_FRAMEBUFFER,pingFbo[target]);blur.set("uHorizontal",pass%2==0?1:0);
            bindColor(pingColor[source]);glDrawArrays(GL_TRIANGLES,0,3);source=target;
        }
        glBindFramebuffer(GL_FRAMEBUFFER,0);glViewport(0,0,width,height);
        composite.use();composite.set("uScene",0);composite.set("uBloom",1);
        composite.set("uStrength",.52f);bindColor(sceneColor);bindColor(pingColor[source],1);
        glDrawArrays(GL_TRIANGLES,0,3);
        glActiveTexture(GL_TEXTURE0);glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
    }
};
struct Frustum {
    vec4 planes[6];
    explicit Frustum(const mat4& vp){
        vec4 r[4];
        for(int i=0;i<4;i++)r[i]=vec4(vp[0][i],vp[1][i],vp[2][i],vp[3][i]);
        for(int i=0;i<3;i++){
            planes[2*i]=r[3]+r[i];planes[2*i+1]=r[3]-r[i];
        }
        for(auto& p:planes)p/=glm::length(vec3(p));
    }
    bool visible(vec3 center,float radius)const{
        for(const auto& p:planes)if(glm::dot(vec3(p),center)+p.w < -radius)return false;
        return true;
    }
};
struct Vertex {vec3 p,n;vec2 uv;};
class Mesh {
    GLuint vao=0,vbo=0,ebo=0;GLsizei count=0;
public:
    Mesh(const std::vector<Vertex>& vertices,const std::vector<unsigned>& indices):count(GLsizei(indices.size())){
        glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);glGenBuffers(1,&ebo);
        glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(vertices.size()*sizeof(Vertex)),vertices.data(),GL_STATIC_DRAW);
        glBindBuffer(GL_ELEMENT_ARRAY_BUFFER,ebo);
        glBufferData(GL_ELEMENT_ARRAY_BUFFER,GLsizeiptr(indices.size()*sizeof(unsigned)),indices.data(),GL_STATIC_DRAW);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,p));
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,3,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,n));
        glEnableVertexAttribArray(2);glVertexAttribPointer(2,2,GL_FLOAT,GL_FALSE,sizeof(Vertex),(void*)offsetof(Vertex,uv));
        glBindVertexArray(0);
    }
    ~Mesh(){glDeleteBuffers(1,&ebo);glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);}
    void draw()const{glBindVertexArray(vao);glDrawElements(GL_TRIANGLES,count,GL_UNSIGNED_INT,nullptr);}
};
std::unique_ptr<Mesh> cube(){
    std::vector<Vertex> verts;std::vector<unsigned> idx;
    const vec3 normals[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
    for(vec3 n:normals){
        vec3 a=std::abs(n.y)>.5f?vec3(1,0,0):glm::normalize(glm::cross(vec3(0,1,0),n));
        vec3 b=glm::cross(n,a);unsigned i=unsigned(verts.size());
        verts.push_back({n*.5f-a*.5f-b*.5f,n,{0,0}});
        verts.push_back({n*.5f+a*.5f-b*.5f,n,{1,0}});
        verts.push_back({n*.5f+a*.5f+b*.5f,n,{1,1}});
        verts.push_back({n*.5f-a*.5f+b*.5f,n,{0,1}});
        idx.insert(idx.end(),{i,i+1,i+2,i,i+2,i+3});
    }
    return std::make_unique<Mesh>(verts,idx);
}
std::unique_ptr<Mesh> cone(float top,int sides){
    std::vector<Vertex> verts;std::vector<unsigned> idx;
    for(int i=0;i<=sides;++i){
        float a=2*sim::pi*i/sides;vec3 radial{std::cos(a),0,std::sin(a)};
        vec3 n=glm::normalize(radial+vec3(0,1-top,0));
        verts.push_back({radial,n,{float(i)/sides,0}});
        verts.push_back({radial*top+vec3(0,1,0),n,{float(i)/sides,1}});
        if(i<sides){unsigned k=unsigned(i*2);idx.insert(idx.end(),{k,k+1,k+2,k+2,k+1,k+3});}
    }
    for(int cap=0;cap<2;++cap){
        float rad=cap?top:1.f;if(rad<.001f)continue;
        unsigned base=unsigned(verts.size());vec3 n{0,cap?1.f:-1.f,0};
        verts.push_back({{0,float(cap),0},n,{.5,.5}});
        for(int i=0;i<=sides;i++){float a=2*sim::pi*i/sides;verts.push_back({{rad*std::cos(a),float(cap),rad*std::sin(a)},n,{0,0}});}
        for(int i=0;i<sides;i++){unsigned k=base+1+unsigned(i);idx.insert(idx.end(),{base,k,k+1});}
    }
    return std::make_unique<Mesh>(verts,idx);
}
std::unique_ptr<Mesh> ground(){
    float r=105,t=52.5f;
    return std::make_unique<Mesh>(std::vector<Vertex>{{{-r,0,-r},{0,1,0},{0,0}},{{-r,0,r},{0,1,0},{0,t}},{{r,0,r},{0,1,0},{t,t}},{{r,0,-r},{0,1,0},{t,0}}},std::vector<unsigned>{0,1,2,0,2,3});
}
std::unique_ptr<Mesh> circle(float inner,int segments=80){
    std::vector<Vertex> verts;std::vector<unsigned> indices;
    for(int i=0;i<=segments;i++){
        float a=2*sim::pi*i/segments;vec3 r{std::cos(a),0,std::sin(a)};
        verts.push_back({r,{0,1,0},{0,0}});verts.push_back({r*inner,{0,1,0},{0,0}});
        if(i<segments){unsigned j=unsigned(i*2);indices.insert(indices.end(),{j,j+1,j+2,j+1,j+3,j+2});}
    }
    return std::make_unique<Mesh>(verts,indices);
}
struct SpriteVertex {vec3 p;vec2 uv;vec4 color;};
class Sprites {
    GLuint vao=0,vbo=0;
public:
    std::vector<SpriteVertex> verts;
    Sprites(){
        glGenVertexArrays(1,&vao);glGenBuffers(1,&vbo);glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glEnableVertexAttribArray(0);glVertexAttribPointer(0,3,GL_FLOAT,GL_FALSE,sizeof(SpriteVertex),(void*)offsetof(SpriteVertex,p));
        glEnableVertexAttribArray(1);glVertexAttribPointer(1,2,GL_FLOAT,GL_FALSE,sizeof(SpriteVertex),(void*)offsetof(SpriteVertex,uv));
        glEnableVertexAttribArray(2);glVertexAttribPointer(2,4,GL_FLOAT,GL_FALSE,sizeof(SpriteVertex),(void*)offsetof(SpriteVertex,color));
        glBindVertexArray(0);verts.reserve(16000);
    }
    ~Sprites(){glDeleteBuffers(1,&vbo);glDeleteVertexArrays(1,&vao);}
    void quad(vec3 a,vec3 b,vec3 c,vec3 d,vec4 uv,vec4 col){
        verts.insert(verts.end(),{{a,{uv.x,uv.y},col},{b,{uv.z,uv.y},col},{c,{uv.z,uv.w},col},{a,{uv.x,uv.y},col},{c,{uv.z,uv.w},col},{d,{uv.x,uv.w},col}});
    }
    void draw(){
        if(verts.empty())return;
        glBindVertexArray(vao);glBindBuffer(GL_ARRAY_BUFFER,vbo);
        glBufferData(GL_ARRAY_BUFFER,GLsizeiptr(verts.size()*sizeof(SpriteVertex)),verts.data(),GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES,0,GLsizei(verts.size()));verts.clear();
    }
};
GLuint uploadTexture(const unsigned char* data,int w,int h,bool repeat,bool mipmaps){
    GLuint t;glGenTextures(1,&t);glBindTexture(GL_TEXTURE_2D,t);
    glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,data);
    if(mipmaps)glGenerateMipmap(GL_TEXTURE_2D);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,repeat?GL_REPEAT:GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,repeat?GL_REPEAT:GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,mipmaps?GL_LINEAR_MIPMAP_LINEAR:GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    return t;
}
struct Part {std::unique_ptr<Mesh> mesh;GLuint tex=0;vec3 color{1};};
struct Model {
    std::vector<Part> parts;
    float radius=1.f; // conservative sphere around normalized model origin
    bool valid()const{return !parts.empty();}
};
struct Lighting {vec3 top,horizon,lightDir,sun,ambient,fog;float density,night;const char* label;};
const Lighting presets[]={
    {{.24,.49,.79},{.72,.82,.89},{-.62,.74,-.27},{.98,.86,.69},{.34,.39,.44},{.72,.82,.89},.023f,0,"MORNING"},
    {{.29,.35,.58},{.89,.50,.29},{-.84,.26,-.45},{1.0,.49,.23},{.38,.31,.38},{.89,.50,.29},.027f,0,"EVENING"},
    {{.017,.03,.083},{.10,.15,.24},{.38,.72,-.44},{.30,.42,.65},{.20,.25,.36},{.10,.15,.24},.024f,1,"NIGHT"}
};
struct Particle {vec3 p,velocity;float life,total,size;int type;};
struct Tracer {vec3 a,b;float life;bool hostile;};
struct Flash {vec3 pos{0};float life=0;};
struct BlastSprite {vec3 p;float age=0, duration=.95f,size=4.f;};
}

struct Renderer::Impl {
    fs::path root,assets;
    Shader world,sky,sprite;
    std::unique_ptr<Bloom> bloom;
    std::unique_ptr<Mesh> box,cylinder,foliage,groundMesh,disc,ring;
    Model drone,tree,bush,gunModel,grenadeModel;
    Sprites batch;
    GLuint skyVAO=0,white=0,groundTex=0,normalTex=0,cloudTex=0,atlas=0,fontTex=0;
    std::vector<GLuint> textures;
    std::vector<Particle> particles;
    std::vector<Tracer> tracers;
    std::vector<BlastSprite> blasts;
    Flash flash;
    GLuint explosionTex=0;
    static constexpr int explosionCols=1,explosionRows=1,explosionFrames=1;
    static constexpr int atlasCell=256;
    static constexpr float explosionDuration=1.0f;
    // Final calibration from the user's imported gun model.
    const float gunYaw=glm::radians(180.f),gunPitch=glm::radians(-20.f),
                gunRoll=glm::radians(20.f),gunScale=1.2f;
    const vec3 gunOffset{.35f,-.28f,-.66f},gunMuzzle{.12f,-.03f,-.90f};
    // Preserve correct muzzle alignment when running without the custom GLB.
    const vec3 fallbackMuzzle{0,0,-.50f};
    static constexpr float droneYaw=0,treeYaw=0,bushYaw=0;
    std::mt19937 rng{98};
    int width=1280,height=720;
    float recoil=0,clock=0;

    Impl(const std::string& r,const std::string& a,bool enableBloom):
        root(r),assets(a),world(root/"shaders/world.vert",root/"shaders/world.frag"),
        sky(root/"shaders/sky.vert",root/"shaders/sky.frag"),
        sprite(root/"shaders/sprite.vert",root/"shaders/sprite.frag"),
        box(cube()),cylinder(cone(1,14)),foliage(cone(.03f,12)),groundMesh(ground()),disc(circle(0)),ring(circle(.96f)){
        if(enableBloom)bloom=std::make_unique<Bloom>(root/"shaders");
        unsigned char pixel[4]={255,255,255,255};
        white=save(uploadTexture(pixel,1,1,false,false));
        groundTex=texture(assetFile({"ground.jpg","ground.jpeg","ground.png"},"ground.png"),true,true);
        normalTex=texture(assetFile({"ground_normal.jpg","ground_normal.jpeg","ground_normal.png"},"ground_normal.png"),true,true);
        cloudTex=texture(assetFile({"cloud.jpg","cloud.png"},"cloud.png"),true,true);
        atlas=particleAtlas();
        fontTex=texture(root/"assets/font.png",false,false);
        auto explosionPath=assetFile({"explosion.png"},"explosion.png");
        if(fs::exists(explosionPath))explosionTex=texture(explosionPath,false,false);
        drone=load(assets/"drone.glb",false);
        tree=load(assets/"tree.glb",true);
        bush=load(assets/"bush.glb",true);
        gunModel=load(assets/"gun.glb",false);
        grenadeModel=load(assets/"grenade.glb",false);
        glGenVertexArrays(1,&skyVAO);
        particles.reserve(1800);tracers.reserve(48);
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
    }
    ~Impl(){
        glDeleteVertexArrays(1,&skyVAO);
        if(!textures.empty())glDeleteTextures(GLsizei(textures.size()),textures.data());
    }
    float random(float a,float b){return std::uniform_real_distribution<float>(a,b)(rng);}
    GLuint save(GLuint tex){textures.push_back(tex);return tex;}
    GLuint texture(const fs::path& path,bool repeat,bool mipmaps,bool flip=false){
        int w,h,c;stbi_set_flip_vertically_on_load(flip);
        unsigned char* data=stbi_load(path.string().c_str(),&w,&h,&c,4);
        if(!data){std::cerr<<"Texture not found: "<<path<<"\n";return white;}
        GLuint t=save(uploadTexture(data,w,h,repeat,mipmaps));stbi_image_free(data);return t;
    }
    fs::path assetFile(std::initializer_list<const char*> names,const char* fallback){
        for(const char* n:names){auto p=assets/n;if(fs::exists(p))return p;}
        return root/"assets"/fallback;
    }
    // Accept standalone transparent PNGs. Resize into a shared GPU atlas once at startup.
    GLuint particleAtlas(){
        const int C=atlasCell,W=C*4;
        std::vector<unsigned char> pixels(size_t(W)*C*4,255);
        stbi_set_flip_vertically_on_load(false);
        const char* names[]={"smoke.png","fire.png","spark.png"};
        for(int cell=0;cell<3;cell++){
            int w=0,h=0,c=0;auto file=assetFile({names[cell]},names[cell]);
            unsigned char* src=fs::exists(file)?stbi_load(file.string().c_str(),&w,&h,&c,4):nullptr;
            if(src)std::cout<<"Loaded particle texture "<<file.filename()<<"\n";
            for(int y=0;y<C;y++)for(int x=0;x<C;x++){
                size_t out=(size_t(y)*W+cell*C+x)*4;
                if(src&&w>0&&h>0){
                    // Bilinear resampling maintains smooth translucent edges.
                    float fx=std::clamp((x+.5f)*w/C-.5f,0.f,float(w-1));
                    float fy=std::clamp((y+.5f)*h/C-.5f,0.f,float(h-1));
                    int x0=int(fx),y0=int(fy),x1=std::min(x0+1,w-1),y1=std::min(y0+1,h-1);
                    float tx=fx-x0,ty=fy-y0;
                    for(int ch=0;ch<4;ch++){
                        auto at=[&](int ix,int iy){return src[(size_t(iy)*w+ix)*4+ch];};
                        pixels[out+ch]=static_cast<unsigned char>((1-ty)*((1-tx)*at(x0,y0)+tx*at(x1,y0))+ty*((1-tx)*at(x0,y1)+tx*at(x1,y1)));
                    }
                }else{
                    float dx=2.f*x/C-1,dy=2.f*y/C-1;
                    pixels[out]=255;pixels[out+1]=cell==1?150:255;pixels[out+2]=cell==1?45:255;
                    pixels[out+3]=static_cast<unsigned char>(255*std::max(0.f,1.f-std::sqrt(dx*dx+dy*dy)));
                }
                // Force the outer pixel transparent; avoids bleeding when texture coordinates are clamped.
                if(x==0||x==C-1||y==0||y==C-1)pixels[out+3]=0;
            }
            if(src)stbi_image_free(src);
        }
        return save(uploadTexture(pixels.data(),W,C,false,false));
    }
    GLuint embedded(const aiTexture* tex){
        if(tex->mHeight==0){
            int w,h,c;stbi_set_flip_vertically_on_load(true);
            unsigned char* d=stbi_load_from_memory(reinterpret_cast<const unsigned char*>(tex->pcData),int(tex->mWidth),&w,&h,&c,4);
            if(!d)return white;
            GLuint id=save(uploadTexture(d,w,h,true,true));stbi_image_free(d);return id;
        }
        std::vector<unsigned char> d(size_t(tex->mWidth)*tex->mHeight*4);
        for(unsigned y=0;y<tex->mHeight;y++) for(unsigned x=0;x<tex->mWidth;x++){
            auto p=tex->pcData[(tex->mHeight-1-y)*tex->mWidth+x];size_t i=(size_t(y)*tex->mWidth+x)*4;
            d[i]=p.r;d[i+1]=p.g;d[i+2]=p.b;d[i+3]=p.a;
        }
        return save(uploadTexture(d.data(),int(tex->mWidth),int(tex->mHeight),true,true));
    }
    Model load(const fs::path& path,bool baseAligned){
        Model result;
        if(!fs::exists(path)){std::cout<<"Using procedural fallback for "<<path.filename()<<"\n";return result;}
        Assimp::Importer importer;
        auto* scene=importer.ReadFile(path.string(),aiProcess_Triangulate|aiProcess_GenSmoothNormals|
            aiProcess_JoinIdenticalVertices|aiProcess_PreTransformVertices|aiProcess_ImproveCacheLocality|
            aiProcess_SortByPType);
        if(!scene||!scene->HasMeshes()){std::cerr<<"Import failed: "<<path<<": "<<importer.GetErrorString()<<"\n";return result;}
        vec3 lo(std::numeric_limits<float>::max()),hi(-std::numeric_limits<float>::max());
        size_t triangles=0;
        for(unsigned i=0;i<scene->mNumMeshes;i++){
            auto* m=scene->mMeshes[i];triangles+=m->mNumFaces;
            for(unsigned j=0;j<m->mNumVertices;j++){
                auto p=m->mVertices[j];lo=glm::min(lo,vec3(p.x,p.y,p.z));hi=glm::max(hi,vec3(p.x,p.y,p.z));
            }
        }
        vec3 center=(lo+hi)*.5f;if(baseAligned)center.y=lo.y;
        float dim=baseAligned?hi.y-lo.y:std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z});
        if(dim<.0001f)return result;
        result.radius=glm::length(glm::max(glm::abs(lo-center),glm::abs(hi-center)))/dim;
        std::unordered_map<std::string,GLuint> cache;
        for(unsigned i=0;i<scene->mNumMeshes;i++){
            auto* m=scene->mMeshes[i];
            std::vector<Vertex> verts;std::vector<unsigned> idx;
            verts.reserve(m->mNumVertices);idx.reserve(size_t(m->mNumFaces)*3);
            for(unsigned j=0;j<m->mNumVertices;j++){
                auto p=m->mVertices[j];auto n=m->HasNormals()?m->mNormals[j]:aiVector3D(0,1,0);
                auto uv=m->HasTextureCoords(0)?m->mTextureCoords[0][j]:aiVector3D();
                verts.push_back({(vec3(p.x,p.y,p.z)-center)/dim,{n.x,n.y,n.z},{uv.x,uv.y}});
            }
            for(unsigned j=0;j<m->mNumFaces;j++){
                const auto& face=m->mFaces[j];if(face.mNumIndices==3)idx.insert(idx.end(),face.mIndices,face.mIndices+3);
            }
            if(idx.empty())continue;
            vec3 col(1);GLuint tex=white;
            if(m->mMaterialIndex<scene->mNumMaterials){
                auto* mat=scene->mMaterials[m->mMaterialIndex];
                aiColor4D c(1,1,1,1);
                if(mat->Get(AI_MATKEY_BASE_COLOR,c)!=AI_SUCCESS)mat->Get(AI_MATKEY_COLOR_DIFFUSE,c);
                col={c.r,c.g,c.b};
                aiString file;
                if(mat->GetTexture(aiTextureType_BASE_COLOR,0,&file)==AI_SUCCESS||
                   mat->GetTexture(aiTextureType_DIFFUSE,0,&file)==AI_SUCCESS){
                    std::string key=file.C_Str();auto it=cache.find(key);
                    if(it!=cache.end())tex=it->second;
                    else{
                        auto* embeddedTex=scene->GetEmbeddedTexture(file.C_Str());
                        tex=embeddedTex?embedded(embeddedTex):texture(path.parent_path()/key,true,true,true);
                        cache[key]=tex;
                    }
                }
            }
            result.parts.push_back({std::make_unique<Mesh>(verts,idx),tex,col});
        }
        std::cout<<"Loaded "<<path.filename()<<" ("<<triangles<<" faces, "<<result.parts.size()<<" parts)\n";
        if(triangles>30000)std::cout<<"Tip: use a lower-poly export for this model if FPS is low.\n";
        return result;
    }
    void bind(GLuint tex,int unit=0){glActiveTexture(GL_TEXTURE0+unit);glBindTexture(GL_TEXTURE_2D,tex);}
    void drawMesh(const Mesh& mesh,mat4 m,vec3 tint,GLuint textureId=0,float shininess=24,float spec=.11f,float emissive=0,float alpha=1,bool unlit=false,bool isGround=false){
        world.set("uModel",m);world.set("uTint",tint);world.set("uTextured",textureId?1:0);
        world.set("uGround",isGround?1:0);world.set("uUnlit",unlit?1:0);
        world.set("uAlpha",alpha);world.set("uEmissive",emissive);world.set("uShininess",shininess);world.set("uSpecular",spec);
        bind(textureId?textureId:white);mesh.draw();
    }
    void drawModel(const Model& model,mat4 m,float spec=.11f){
        for(const Part& part:model.parts)drawMesh(*part.mesh,m,part.color,part.tex,32,spec);
    }
    void treeDraw(const sim::Tree& t,vec3 camera,const Frustum& frustum){
        vec3 pos=v(t.pos);float distance=glm::length(pos-camera);
        if(distance>107||!frustum.visible(pos,t.height*(tree.valid()?tree.radius:1.2f)))return;
        mat4 m=T(pos)*R(t.yaw+treeYaw,{0,1,0})*S(vec3(t.height));
        if(tree.valid()){drawModel(tree,m,.025f);return;}
        // Unit-height evergreen: trunk and three layers of sparse silhouette.
        drawMesh(*cylinder,m*S({.071f,.67f,.071f}),{.28f,.19f,.12f},0,8,.01f);
        for(int i=0;i<3;i++){
            float off=.22f+i*.22f;
            float radius=.30f-i*.067f;
            drawMesh(*foliage,m*T({0,off,0})*S({radius,.42f-i*.035f,radius}),vec3(.18f,.29f,.12f)*(1.f+i*.10f),0,9,.01f);
        }
    }
    void droneDraw(const sim::Drone& d){
        mat4 m=T(v(d.pos))*R(d.yaw,{0,1,0})*R(d.pitch,{1,0,0})*R(d.roll,{0,0,1});
        if(drone.valid()){drawModel(drone,m*R(droneYaw,{0,1,0})*S(vec3(2.7f)),.25f);return;}
        vec3 metal=d.state==sim::State::Down?vec3(.12,.13,.13):vec3(.29,.34,.39);
        drawMesh(*box,m*S({1.00f,.38f,1.19f}),metal,0,48,.26f);
        drawMesh(*box,m*T({0,.23f,.12f})*S({.65f,.14f,.70f}),{.12f,.17f,.22f},0,35,.18f);
        drawMesh(*box,m*T({0,-.08f,-.64f})*S({.35f,.17f,.10f}),{.20f,.64f,.87f},0,20,.1f,d.state==sim::State::Down?0:1.0f);
        for(int x:{-1,1})for(int z:{-1,1}){
            vec3 arm{.76f*x,0,.76f*z};
            float a=std::atan2(arm.x,arm.z);
            drawMesh(*box,m*T(arm*.57f)*R(a,{0,1,0})*S({.15f,.13f,.91f}),metal,0,35,.24f);
            drawMesh(*cylinder,m*T(arm+vec3(0,-.08f,0))*S({.19f,.21f,.19f}),{.09f,.13f,.16f},0,40,.3f);
            float spin=d.state==sim::State::Down?0.f:clock*35*x*z;
            mat4 rotor=m*T(arm+vec3(0,.16f,0))*R(spin,{0,1,0});
            drawMesh(*box,rotor*S({.77f,.036f,.105f}),{.11f,.13f,.15f},0,20,.12f);
            drawMesh(*box,rotor*R(sim::pi*.5f,{0,1,0})*S({.77f,.036f,.09f}),{.11f,.13f,.15f},0,20,.12f);
        }
    }
    void addParticle(vec3 p,vec3 velocity,float life,float size,int type){
        if(particles.size()<1800)particles.push_back({p,velocity,life,life,size,type});
    }
    void burst(vec3 p,int n,float strength,bool groundImpact){
        // Fast luminous core, glowing embers and rising turbulent smoke.
        for(int i=0;i<n;i++){
            vec3 direction{random(-1,1),random(groundImpact?.05f:-.75f,1.f),random(-1,1)};
            if(glm::length(direction)<.02f)direction.y=1;
            direction=glm::normalize(direction);
            int type=i<n/3?1:(i<2*n/3?0:2);
            float life=type==0?random(2.0f,4.0f):type==1?random(.3f,.95f):random(.35f,1.15f);
            float size=type==2?random(.06f,.14f):type==0?random(.6f,1.4f):random(.55f,1.25f);
            float speed=type==0?random(.7f,strength*.55f):random(1.8f,strength);
            addParticle(p+direction*random(.02f,.35f),direction*speed,life,size,type);
        }
    }
    void explosion(vec3 p,bool large){
        burst(p,large?108:76,large?9.f:7.f,large);
        flash={p,.34f};
        blasts.push_back({p,0,explosionDuration,large?5.5f:3.2f});
    }
    void consume(const sim::Simulation& s){
        for(auto& e:s.events){
            vec3 p=v(e.pos);
            switch(e.type){
            case sim::Effect::Smoke:
                addParticle(p,{random(-.45f,.45f),random(.65f,1.1f),random(-.45f,.45f)},2.f,random(.45f,.7f),0);break;
            case sim::Effect::Explosion:explosion(p,false);break;
            case sim::Effect::GrenadeBlast:explosion(p,true);break;
            case sim::Effect::GroundImpact:burst(p,34,4.f,true);break;
            case sim::Effect::EnemyShot:tracers.push_back({p,v(e.end),.13f,true});break;
            case sim::Effect::PlayerShot:tracers.push_back({p,v(e.end),.07f,false});recoil=1;break;
            case sim::Effect::Hit:
                for(int i=0;i<9;i++)addParticle(p,{random(-3,3),random(-2,3),random(-3,3)},random(.15f,.4f),.13f,2);
                break;
            }
        }
    }
    void update(float dt){
        clock+=dt;recoil=std::max(0.f,recoil-dt*8.f);flash.life=std::max(0.f,flash.life-dt);
        for(auto& b:blasts)b.age+=dt;
        blasts.erase(std::remove_if(blasts.begin(),blasts.end(),[](auto& b){return b.age>=b.duration;}),blasts.end());
        for(auto& q:particles){
            q.life-=dt;
            if(q.type==2)q.velocity.y-=5.f*dt;
            if(q.type==0){
                q.velocity.y+=.36f*dt;
                q.velocity.x+=std::sin(q.p.z*1.7f+clock*2.f)*.4f*dt;
                q.velocity.z+=std::cos(q.p.x*1.5f+clock*1.8f)*.35f*dt;
            }
            q.velocity*=std::exp(-(q.type==2?.35f:1.5f)*dt);
            q.p+=q.velocity*dt;q.p.y=std::max(q.p.y,.08f);
        }
        particles.erase(std::remove_if(particles.begin(),particles.end(),[](auto& q){return q.life<=0;}),particles.end());
        for(auto& q:tracers)q.life-=dt;
        tracers.erase(std::remove_if(tracers.begin(),tracers.end(),[](auto& q){return q.life<=0;}),tracers.end());
    }
    vec4 atlasUV(int type)const{
        // Half-texel inset keeps adjacent cells from bleeding into each other.
        return {(type*atlasCell+.5f)/(atlasCell*4),.5f/atlasCell,((type+1)*atlasCell-.5f)/(atlasCell*4),(atlasCell-.5f)/atlasCell};
    }
    void particlesDraw(mat4 vp,vec3 camera,vec3 right,vec3 up,vec3 muzzle,float fogDensity){
        sprite.use();sprite.set("uVP",vp);sprite.set("uTexture",0);sprite.set("uCamera",camera);
        sprite.set("uFogDensity",fogDensity);bind(atlas);
        glEnable(GL_BLEND);glDepthMask(GL_FALSE);
        std::sort(particles.begin(),particles.end(),[&](const Particle& a,const Particle& b){vec3 x=a.p-camera,y=b.p-camera;return glm::dot(x,x)>glm::dot(y,y);});
        for(int layer=0;layer<2;++layer){
            glBlendFunc(GL_SRC_ALPHA,layer==0?GL_ONE_MINUS_SRC_ALPHA:GL_ONE);
            sprite.set("uEmission",layer==0?1.f:2.2f);
            for(auto& p:particles){
                if((layer==0)!=(p.type==0))continue;
                float f=p.life/p.total,phase=1.f-f;
                float size=p.size*(p.type==0?1.0f+2.1f*phase:.75f+1.15f*phase);
                float spin=std::sin(p.p.x*2.4f+p.p.z*.7f)*2.f+phase*.5f;
                vec3 a=(right*std::cos(spin)+up*std::sin(spin))*size;
                vec3 b=(up*std::cos(spin)-right*std::sin(spin))*size;
                float fade=std::min(1.f,phase*14.f)*f;
                vec4 col=p.type==0?vec4(.74f,.73f,.70f,fade*.72f):
                    p.type==1?vec4(1,.85f+.15f*f,.64f+.36f*f,fade):
                    vec4(1,.75f,.36f,std::min(1.f,2*f));
                if(p.type==2){a=right*size;b=up*size*2.7f;}
                batch.quad(p.p-a+b,p.p+a+b,p.p+a-b,p.p-a-b,atlasUV(p.type),col);
            }
            batch.draw();
        }
        glBlendFunc(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA);
        if(explosionTex && explosionTex!=white){
            sprite.set("uEmission",1.55f);
            bind(explosionTex);
            for(const auto& b:blasts){
                float f=std::clamp(b.age/b.duration,0.f,.999f);
                int frame=std::min(explosionFrames-1,int(f*explosionFrames));
                float u=float(frame%explosionCols)/explosionCols,vv=float(frame/explosionCols)/explosionRows;
                vec4 uv{u,vv,u+1.f/explosionCols,vv+1.f/explosionRows};
                float size=b.size*(.35f+.65f*std::sqrt(f));
                vec3 pos=b.p+vec3(0,size*.48f,0),a=right*size,bv=up*size;
                batch.quad(pos-a+bv,pos+a+bv,pos+a-bv,pos-a-bv,uv,{1,1,1,std::min(1.f,(1.f-f)*4.f)});
            }
            batch.draw();bind(atlas);
        }
        sprite.set("uEmission",1.65f);
        for(auto& t:tracers){
            // The player trail is a brief visual effect attached to the same
            // animated muzzle as the flash. Its endpoint remains the simulated
            // hit point; collision/aiming still use the reticle ray.
            vec3 origin=t.hostile?t.a:muzzle;
            vec3 direction=t.b-origin;
            if(glm::length(direction)<.001f)continue;
            vec3 side=glm::cross(direction,camera-(origin+t.b)*.5f);
            if(glm::length(side)<.001f)side=right;
            side=glm::normalize(side)*(t.hostile?.045f:.023f);
            batch.quad(origin-side,t.b-side,t.b+side,origin+side,atlasUV(3),t.hostile?vec4(1,.27f,.10f,.80f):vec4(1,.78f,.24f,.90f));
        }
        batch.draw();glDepthMask(GL_TRUE);glDisable(GL_BLEND);
    }
    void quad(float x,float y,float w,float h,vec4 uv,vec4 c){
        batch.quad({x,y,0},{x+w,y,0},{x+w,y+h,0},{x,y+h,0},uv,c);
    }
    void rect(float x,float y,float w,float h,vec4 c){quad(x,y,w,h,atlasUV(3),c);}
    void label(float x,float y,const std::string& text,float scale=1,vec4 color=vec4(1)){
        for(unsigned char ch:text){
            if(ch<32||ch>127)ch='?';unsigned i=ch-32;
            float u=float(i%16)/16, vv=float(i/16)/6;
            quad(x,y,16*scale,24*scale,{u,vv,u+1.f/16,vv+1.f/6},color);x+=11.f*scale;
        }
    }
    void hud(const sim::Simulation& s,bool captured,bool visible){
        glDisable(GL_DEPTH_TEST);glEnable(GL_BLEND);sprite.use();sprite.set("uTexture",0);
        sprite.set("uFogDensity",0.f);sprite.set("uEmission",1.f);
        sprite.set("uVP",glm::ortho(0.f,float(width),float(height),0.f,-1.f,1.f));bind(atlas);
        float w=float(width),h=float(height),cx=w*.5f,cy=h*.5f;
        const vec4 pale(.95f,.97f,.98f,.96f),dark(.015f,.025f,.035f,.74f),red(1,.22f,.13f,1);
        vec4 health=s.playerHealth>30?vec4(.40f,.88f,.58f,1):red;
        bool done=s.finished||s.defeated;
        if(visible&&!done){
            rect(20,h-75,200,51,dark);
            rect(31,h-37,178,5,{.23f,.25f,.27f,.8f});
            rect(31,h-37,178*s.playerHealth/100.f,5,health);
            rect(w-220,h-75,200,51,dark);
        }
        if(!done){
            // An aiming reticle, independent of the two HUD counters.
            rect(cx-10,cy-1,6,2,pale);rect(cx+4,cy-1,6,2,pale);
            rect(cx-1,cy-10,2,6,pale);rect(cx-1,cy+4,2,6,pale);
            if(s.lastHit>0)rect(cx-2,cy-2,4,4,{1,.52f,.16f,1});
        }
        if(s.damageFlash>0&&!done){
            float a=s.damageFlash*.55f;
            rect(0,0,w,14,{1,.04f,.01f,a});rect(0,h-14,w,14,{1,.04f,.01f,a});
            rect(0,0,14,h,{1,.04f,.01f,a});rect(w-14,0,14,h,{1,.04f,.01f,a});
        }
        if(!s.grenades.empty()&&!done){
            rect(cx-131,20,262,57,{.15f,.015f,.012f,.84f});rect(cx-131,20,262,3,red);
        }
        if(done||!captured){rect(cx-220,cy-70,440,140,dark);rect(cx-220,cy-70,440,2,s.defeated?red:health);}
        batch.draw();bind(fontTex);
        if(visible&&!done){
            label(31,h-68,"HEALTH "+std::to_string(s.playerHealth),1.1f,health);
            std::string text="AMMO "+std::to_string(s.ammo)+" / "+std::to_string(s.reserveAmmo);
            label(w-209,h-68,text,1.05f,pale);
            if(s.reloadTimer>0)label(w-209,h-43,"RELOADING",.74f,pale);
            else if(!s.ammo)label(w-209,h-43,s.reserveAmmo?"R TO RELOAD":"OUT OF AMMO",.74f,red);
        }
        if(!s.grenades.empty()&&!done){
            float remaining=std::max(0.f,sim::grenadeFuse-s.grenades.front().age);
            int tenths=int(std::ceil(remaining*10.f));
            std::string countdown=std::to_string(tenths/10)+"."+std::to_string(tenths%10)+" s";
            label(cx-106,25,s.inDanger()?"GRENADE! MOVE OUT":"GRENADE INCOMING",1.05f,red);
            label(cx-72,49,"DETONATION "+countdown,.80f,pale);
        }
        if(done){
            label(cx-132,cy-47,s.defeated?"PLAYER DOWN":"SIMULATION COMPLETE",1.2f,s.defeated?red:health);
            label(cx-139,cy+13,"F5 to restart   Q to quit",.95f,pale);
        }else if(!captured){
            label(cx-122,cy-47,"SIMULATION PAUSED",1.2f,pale);
            label(cx-148,cy-7,"Click to capture the mouse",1,pale);
            label(cx-173,cy+27,"WASD / Shift / LMB / R reload",.90f,pale);
        }
        batch.draw();glDisable(GL_BLEND);glEnable(GL_DEPTH_TEST);
    }
    void render(const sim::Simulation& s,int setting,float /* fps */,bool captured,bool hudVisible){
        const Lighting& l=presets[std::clamp(setting,0,2)];
        vec3 camera=v(s.player),forward=v(s.aim),right=glm::normalize(glm::cross(forward,vec3(0,1,0)));
        vec3 up=glm::normalize(glm::cross(right,forward));
        mat4 view=glm::lookAt(camera,camera+forward,up);
        mat4 proj=glm::perspective(glm::radians(67.f),float(width)/height,.08f,150.f);
        mat4 vp=proj*view;
        Frustum frustum(vp);
        // Compute the animated viewmodel and its calibrated muzzle once.
        // Both the world tracer and first-person flash use this exact point.
        float reloadDrop=s.reloadTimer>0?.17f:0.f;
        mat4 gun=glm::inverse(view)*T(gunOffset+vec3(0,-reloadDrop,recoil*.065f))*R(recoil*.045f,{1,0,0});
        vec3 muzzle=vec3(gun*vec4(gunModel.valid()?gunMuzzle:fallbackMuzzle,1));
        bool bloomActive=bloom&&bloom->begin(width,height);
        glViewport(0,0,width,height);glClearColor(l.horizon.x,l.horizon.y,l.horizon.z,1);glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        glDisable(GL_DEPTH_TEST);glDepthMask(GL_FALSE);sky.use();sky.set("uInvVP",glm::inverse(vp));
        sky.set("uCamera",camera);sky.set("uSkyTop",l.top);sky.set("uSkyHorizon",l.horizon);
        sky.set("uSunDir",glm::normalize(l.lightDir));sky.set("uSunColor",l.sun);sky.set("uNight",l.night);sky.set("uTime",clock);
        sky.set("uCloud",0);bind(cloudTex);glBindVertexArray(skyVAO);glDrawArrays(GL_TRIANGLES,0,3);
        glDepthMask(GL_TRUE);glEnable(GL_DEPTH_TEST);
        world.use();world.set("uVP",vp);world.set("uCamera",camera);world.set("uViewDir",forward);
        world.set("uSunDir",glm::normalize(l.lightDir));world.set("uSunColor",l.sun);world.set("uAmbient",l.ambient);
        world.set("uFog",l.fog);world.set("uFogDensity",l.density);world.set("uNight",l.night);
        world.set("uBlastPos",flash.pos);world.set("uBlastStrength",flash.life/.34f);
        world.set("uDiffuse",0);world.set("uNormalMap",1);bind(normalTex,1);
        drawMesh(*groundMesh,mat4(1),{1,1,1},groundTex,10,.035f,0,1,false,true);
        // Cheap contact shadows, tinted and flattened cylinders (no shadow map).
        glEnable(GL_BLEND);glDepthMask(GL_FALSE);
        for(auto& t:s.trees)if(frustum.visible(v(t.pos),t.height*.40f))drawMesh(*disc,T(v(t.pos)+vec3(.4f,.012f,.1f))*S({t.height*.29f,1.f,t.height*.20f}),{.06f,.075f,.045f},0,1,0,0,.25f,true);
        for(auto& d:s.drones)if(d.state!=sim::State::Dormant){
            float opacity=d.state==sim::State::Down?.29f:.14f;
            drawMesh(*disc,T({d.pos.x,.02f,d.pos.z})*S({1.4f,1.f,1.05f}),{.04f,.06f,.04f},0,1,0,0,opacity,true);
        }
        // Exact damage radius, not an approximate screen-space indicator.
        for(const auto& g:s.grenades){
            float pulse=.5f+.5f*std::sin(g.age*(g.age>2.f?17.f:8.f));
            mat4 zone=T({g.target.x,.031f,g.target.z})*S({sim::grenadeRadius,1,sim::grenadeRadius});
            drawMesh(*disc,zone,{1,.07f,.025f},0,1,0,0,.15f+.10f*pulse,true);
            drawMesh(*ring,T({g.target.x,.045f,g.target.z})*S({sim::grenadeRadius,1,sim::grenadeRadius}),{1,.18f,.035f},0,1,0,0,.68f+.31f*pulse,true);
            float progress=std::clamp(g.age/sim::grenadeFuse,0.f,1.f);
            float radius=std::max(.2f,sim::grenadeRadius*(1-progress));
            drawMesh(*ring,T({g.target.x,.043f,g.target.z})*S({radius,1,radius}),{1,.65f,.13f},0,1,0,0,.55f,true);
        }
        for(const auto& b:blasts){
            if(b.p.y>.5f)continue;
            float age=b.age/.50f;if(age>=1)continue;
            float r=std::max(.1f,age*sim::grenadeRadius);
            drawMesh(*ring,T({b.p.x,.05f,b.p.z})*S({r,1,r}),{1,.52f,.18f},0,1,0,0,(1-age)*.7f,true);
        }
        glDepthMask(GL_TRUE);glDisable(GL_BLEND);
        for(auto& t:s.trees)treeDraw(t,camera,frustum);
        for(const auto& b:s.bushes){
            vec3 pos=v(b.pos);
            if(glm::length(camera-pos)>75)continue;
            if(!frustum.visible(pos,b.height*(bush.valid()?bush.radius:1.5f)))continue;
            mat4 m=T(pos)*R(b.yaw+bushYaw,{0,1,0});
            if(bush.valid())drawModel(bush,m*S(vec3(b.height)),.02f);
            else{
                for(int j=0;j<3;j++)
                    drawMesh(*foliage,m*T({(j-1)*b.height*.3f,0,0})*S({b.height*.46f,b.height*(j==1?.75f:.5f),b.height*.42f}),{.25f,.36f,.15f},0,6,.02f);
            }
        }
        for(auto& d:s.drones)if(d.state!=sim::State::Dormant)droneDraw(d);
        for(const auto& g:s.grenades){
            mat4 gm=T(v(g.pos))*R(g.age*7.f,{.5f,1.f,.2f});
            if(grenadeModel.valid())drawModel(grenadeModel,gm*S(vec3(.34f)),.18f);
            else{
                drawMesh(*cylinder,gm*T({0,-.13f,0})*S({.11f,.26f,.11f}),{.18f,.22f,.16f},0,22,.16f);
                drawMesh(*box,gm*T({0,.12f,0})*S({.13f,.06f,.13f}),{.90f,.12f,.035f},0,16,.2f,1.2f);
            }
        }
        particlesDraw(vp,camera,right,up,muzzle,l.density);
        if(!s.finished&&!s.defeated){
            // First-person viewmodel: user-supplied GLB, or built-in geometry.
            glClear(GL_DEPTH_BUFFER_BIT);world.use();world.set("uFogDensity",0.f);
            if(gunModel.valid()){
                drawModel(gunModel,gun*R(gunYaw,{0,1,0})*R(gunPitch,{1,0,0})*R(gunRoll,{0,0,1})*S(vec3(gunScale)),.24f);
            }else{
            drawMesh(*box,gun*S({.20f,.19f,.51f}),{.16f,.20f,.24f},0,36,.22f);
            drawMesh(*box,gun*T({0,.105f,-.07f})*S({.14f,.055f,.36f}),{.28f,.34f,.38f},0,35,.25f);
            drawMesh(*box,gun*T({0,-.11f,.13f})*R(-.28f,{1,0,0})*S({.12f,.20f,.16f}),{.11f,.14f,.16f},0,16,.13f);
            drawMesh(*cylinder,gun*T({0,0,-.24f})*R(-sim::pi*.5f,{1,0,0})*S({.066f,.25f,.066f}),{.12f,.15f,.18f},0,38,.21f);
            drawMesh(*box,gun*T({0,.145f,-.15f})*S({.024f,.04f,.035f}),{.25f,.78f,.93f},0,10,0,1);
            }
            if(recoil>.72f){
                sprite.use();sprite.set("uVP",vp);sprite.set("uTexture",0);sprite.set("uFogDensity",0.f);sprite.set("uEmission",2.5f);bind(atlas);
                vec3 a=right*.17f,b=up*.17f;
                glEnable(GL_BLEND);glDepthMask(GL_FALSE);batch.quad(muzzle-a+b,muzzle+a+b,muzzle+a-b,muzzle-a-b,atlasUV(1),{1,1,1,.9f});batch.draw();
                glDepthMask(GL_TRUE);glDisable(GL_BLEND);
            }

        }
        if(bloomActive)bloom->finish(skyVAO);
        hud(s,captured,hudVisible);
    }
};
Renderer::Renderer(const std::string& root,const std::string& assetsDir,bool enableBloom):p(std::make_unique<Impl>(root,assetsDir,enableBloom)){}
Renderer::~Renderer()=default;
void Renderer::resize(int w,int h){p->width=std::max(1,w);p->height=std::max(1,h);}
void Renderer::resetEffects(){p->particles.clear();p->tracers.clear();p->blasts.clear();p->flash={};p->clock=p->recoil=0;}
void Renderer::processEvents(const sim::Simulation& s){p->consume(s);}
void Renderer::update(float dt){p->update(dt);}
void Renderer::draw(const sim::Simulation& s,int setting,float fps,bool captured,bool showHud){p->render(s,setting,fps,captured,showHud);}
