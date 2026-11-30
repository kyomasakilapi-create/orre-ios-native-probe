#include "synthetic_scene.h"
#include "mtl/glmtl.h"
#include <GL/glcorearb.h>
#include <cstdio>
#include <cstring>

namespace {
#define FUNCTIONS(X) \
 X(PFNGLCREATESHADERPROC,CreateShader) X(PFNGLSHADERSOURCEPROC,ShaderSource) \
 X(PFNGLCOMPILESHADERPROC,CompileShader) X(PFNGLGETSHADERIVPROC,GetShaderiv) \
 X(PFNGLCREATEPROGRAMPROC,CreateProgram) X(PFNGLATTACHSHADERPROC,AttachShader) \
 X(PFNGLLINKPROGRAMPROC,LinkProgram) X(PFNGLGETPROGRAMIVPROC,GetProgramiv) X(PFNGLBINDATTRIBLOCATIONPROC,BindAttribLocation) \
 X(PFNGLGETPROGRAMINFOLOGPROC,GetProgramInfoLog) X(PFNGLUSEPROGRAMPROC,UseProgram) \
 X(PFNGLDELETESHADERPROC,DeleteShader) X(PFNGLDELETEPROGRAMPROC,DeleteProgram) \
 X(PFNGLGENVERTEXARRAYSPROC,GenVertexArrays) X(PFNGLBINDVERTEXARRAYPROC,BindVertexArray) \
 X(PFNGLDELETEVERTEXARRAYSPROC,DeleteVertexArrays) X(PFNGLGENBUFFERSPROC,GenBuffers) \
 X(PFNGLBINDBUFFERPROC,BindBuffer) X(PFNGLBUFFERDATAPROC,BufferData) X(PFNGLDELETEBUFFERSPROC,DeleteBuffers) \
 X(PFNGLENABLEVERTEXATTRIBARRAYPROC,EnableVertexAttribArray) X(PFNGLVERTEXATTRIBPOINTERPROC,VertexAttribPointer) \
 X(PFNGLVIEWPORTPROC,Viewport) X(PFNGLCLEARCOLORPROC,ClearColor) X(PFNGLCLEARPROC,Clear) \
 X(PFNGLDRAWARRAYSPROC,DrawArrays) X(PFNGLREADPIXELSPROC,ReadPixels) X(PFNGLFINISHPROC,Finish) \
 X(PFNGLGENTEXTURESPROC,GenTextures) X(PFNGLBINDTEXTUREPROC,BindTexture) X(PFNGLTEXIMAGE2DPROC,TexImage2D) \
 X(PFNGLTEXPARAMETERIPROC,TexParameteri) X(PFNGLDELETETEXTURESPROC,DeleteTextures) \
 X(PFNGLACTIVETEXTUREPROC,ActiveTexture) X(PFNGLGETUNIFORMLOCATIONPROC,GetUniformLocation) X(PFNGLUNIFORM1IPROC,Uniform1i) \
 X(PFNGLBINDFRAMEBUFFERPROC,BindFramebuffer) X(PFNGLDISABLEPROC,Disable) X(PFNGLPIXELSTOREIPROC,PixelStorei)
#define FIELD(type,name) type name;
struct API { FUNCTIONS(FIELD) } gl{};
#undef FIELD
bool load(char *error,size_t capacity) {
#define LOAD(type,name) gl.name=reinterpret_cast<type>(glmtl::getProc("gl" #name)); if(!gl.name) {std::snprintf(error,capacity,"必須入口がありません: gl%s",#name); return false;}
    FUNCTIONS(LOAD)
#undef LOAD
    return true;
}
unsigned program(const char *vertex,const char *fragment,char *error,size_t capacity) {
    const unsigned vs=gl.CreateShader(GL_VERTEX_SHADER),fs=gl.CreateShader(GL_FRAGMENT_SHADER);
    gl.ShaderSource(vs,1,&vertex,nullptr); gl.ShaderSource(fs,1,&fragment,nullptr);
    gl.CompileShader(vs); gl.CompileShader(fs);
    const unsigned result=gl.CreateProgram(); gl.AttachShader(result,vs); gl.AttachShader(result,fs);
    gl.BindAttribLocation(result,0,"p"); gl.BindAttribLocation(result,1,"c"); gl.BindAttribLocation(result,1,"uv");
    gl.LinkProgram(result);
    int linked=0; gl.GetProgramiv(result,GL_LINK_STATUS,&linked);
    gl.DeleteShader(vs); gl.DeleteShader(fs);
    if(!linked) { gl.GetProgramInfoLog(result,static_cast<int>(capacity),nullptr,error); gl.DeleteProgram(result); return 0; }
    return result;
}
}
bool OrreSyntheticScene::open() {
    if(colorProgram || textureProgram || !glmtl::active()) return false;
    if(!load(message,sizeof(message))) return false;
    const char *cv="#version 330 core\nlayout(location=0) in vec2 p; layout(location=1) in vec3 c; out vec3 v; void main(){gl_Position=vec4(p,0,1);v=c;}";
    const char *cf="#version 330 core\nin vec3 v; layout(location=0) out vec4 o; void main(){o=vec4(v,1);}";
    const char *tv="#version 330 core\nlayout(location=0) in vec2 p; layout(location=1) in vec2 uv; out vec2 v; void main(){gl_Position=vec4(p,0,1);v=uv;}";
    const char *tf="#version 330 core\nin vec2 v; uniform sampler2D image; layout(location=0) out vec4 o; void main(){o=texture(image,v);}";
    colorProgram=program(cv,cf,message,sizeof(message));
    textureProgram=program(tv,tf,message,sizeof(message));
    if(!colorProgram || !textureProgram) { close(); return false; }
    gl.GenVertexArrays(1,&vao); gl.GenBuffers(1,&buffer); gl.GenTextures(1,&textureName);
    gl.ActiveTexture(GL_TEXTURE0); gl.BindTexture(GL_TEXTURE_2D,textureName);
    const unsigned char pixels[]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255};
    gl.PixelStorei(GL_UNPACK_ALIGNMENT,1);
    gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,2,2,0,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
    gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    return vao && buffer && textureName;
}
bool OrreSyntheticScene::draw(int width,int height,bool textured) {
    if(!colorProgram || !textureProgram || width<1 || height<1 || width>8192 || height>8192 || !glmtl::active()) return false;
    glmtl::setDefaultFramebufferSize(width,height);
    gl.BindFramebuffer(GL_FRAMEBUFFER,0); gl.Viewport(0,0,width,height);
    gl.Disable(GL_SCISSOR_TEST); gl.Disable(GL_DEPTH_TEST); gl.Disable(GL_BLEND); gl.Disable(GL_CULL_FACE);
    gl.ClearColor(8.0f/255,16.0f/255,32.0f/255,1); gl.Clear(GL_COLOR_BUFFER_BIT);
    gl.BindVertexArray(vao); gl.BindBuffer(GL_ARRAY_BUFFER,buffer);
    gl.EnableVertexAttribArray(0); gl.EnableVertexAttribArray(1);
    const float colors[]={-.75f,-.75f,1,0,0,.75f,-.75f,0,1,0,-.75f,.75f,0,0,1};
    const float quad[]={-1,-1,0,0, 1,-1,1,0, -1,1,0,1, -1,1,0,1, 1,-1,1,0, 1,1,1,1};
    const unsigned selected=textured?textureProgram:colorProgram; gl.UseProgram(selected);
    gl.BufferData(GL_ARRAY_BUFFER,textured?sizeof(quad):sizeof(colors),textured?quad:colors,GL_STREAM_DRAW);
    gl.VertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,textured?16:20,nullptr);
    gl.VertexAttribPointer(1,textured?2:3,GL_FLOAT,GL_FALSE,textured?16:20,reinterpret_cast<void*>(8));
    if(textured) {
        gl.ActiveTexture(GL_TEXTURE0); gl.BindTexture(GL_TEXTURE_2D,textureName);
        const int location=gl.GetUniformLocation(selected,"image");
        if(location<0) { std::snprintf(message,sizeof(message),"合成テクスチャーのサンプラーがありません"); return false; }
        gl.Uniform1i(location,0);
    }
    gl.DrawArrays(GL_TRIANGLES,0,textured?6:3);
    return true;
}
bool OrreSyntheticScene::read(unsigned char *rgba,size_t bytes,int width,int height) {
    if(!rgba || width<1 || height<1 || width>8192 || height>8192 || bytes!=size_t(width)*size_t(height)*4 || !colorProgram) return false;
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER,0); gl.BindBuffer(GL_PIXEL_PACK_BUFFER,0); gl.PixelStorei(GL_PACK_ALIGNMENT,1);
    std::memset(rgba,0xcd,bytes); gl.ReadPixels(0,0,width,height,GL_RGBA,GL_UNSIGNED_BYTE,rgba); gl.Finish();
    return true; // 成否は呼出側が読み戻した実画素と既知の値を照合して決める。
}
void OrreSyntheticScene::close() {
    if(!colorProgram && !textureProgram && !vao && !buffer && !textureName) return;
    gl.Finish(); gl.UseProgram(0); gl.BindVertexArray(0); gl.BindBuffer(GL_ARRAY_BUFFER,0); gl.BindTexture(GL_TEXTURE_2D,0);
    if(vao) gl.DeleteVertexArrays(1,&vao);
    if(buffer) gl.DeleteBuffers(1,&buffer);
    if(textureName) gl.DeleteTextures(1,&textureName);
    if(colorProgram) gl.DeleteProgram(colorProgram);
    if(textureProgram) gl.DeleteProgram(textureProgram);
    vao=buffer=textureName=colorProgram=textureProgram=0;
}
