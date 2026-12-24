#pragma once
#include "common.h"

struct TexLib {
    Texture2D white = {0};
    Texture2D plank = {0};       // wood planks along U, rows stacked along V
    Texture2D darkWood = {0};    // dark brown stained wood grain
    Texture2D paintRed = {0};    // red painted wood with tan paint chips
    Texture2D paint = {0};       // neutral weathered paint (tinted by vertex/uColor)
    Texture2D rind = {0};        // golden cheese rind fine curd grain
    Texture2D cheeseFace = {0};  // wheel end face: holes + dark round mouse emblem
    Texture2D cheeseBand = {0};  // brown label band with ROLLY and mouse outline logo
    Texture2D iconAtlas = {0};   // 1024x512: [0..0.5] mouse panel, [0.5..1] cheese panel
    Texture2D rope = {0};        // braided hemp rope
    Texture2D scarf = {0};       // red knit with white stripes near tail tip
    Texture2D glow = {0};        // radial soft halo sprite

    // Baked high-res normal maps & plush fur albedo
    Texture2D cheeseFaceN = {0}, cheeseBandN = {0}, plankN = {0}, rindN = {0}, iconN = {0};
    Texture2D fur = {0}, furN = {0};

    void LoadAll();
    void UnloadAll();
    void SetAnisoAndFilter();
};

Texture2D MakeTextureFromPixels(const std::vector<Color>& px, int w, int h, int wrapMode = TEXTURE_WRAP_REPEAT);
