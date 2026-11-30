#ifndef ORRE_SYNTHETIC_SCENE_H
#define ORRE_SYNTHETIC_SCENE_H
#include <stddef.h>
#include <stdint.h>
/* 原作素材なし。既存Metal描画部の実行検証と専用UIViewで同じ描画を使う。 */
class OrreSyntheticScene {
public:
    bool open();
    bool draw(int width,int height,bool texture);
    bool read(unsigned char *rgba,size_t bytes,int width,int height);
    void close();
    const char *error() const { return message; }
private:
    unsigned colorProgram=0, textureProgram=0, vao=0, buffer=0, textureName=0;
    char message[1024]{};
};
#endif
