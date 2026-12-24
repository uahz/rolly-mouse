#include "baked_res.h"
#include <cstring>

extern "C" const unsigned char _binary_baked_assets_cheese_face_png_start[];
extern "C" const unsigned char _binary_baked_assets_cheese_face_png_end[];
extern "C" const unsigned char _binary_baked_assets_cheese_face_n_png_start[];
extern "C" const unsigned char _binary_baked_assets_cheese_face_n_png_end[];
extern "C" const unsigned char _binary_baked_assets_cheese_band_png_start[];
extern "C" const unsigned char _binary_baked_assets_cheese_band_png_end[];
extern "C" const unsigned char _binary_baked_assets_cheese_band_n_png_start[];
extern "C" const unsigned char _binary_baked_assets_cheese_band_n_png_end[];
extern "C" const unsigned char _binary_baked_assets_plank_png_start[];
extern "C" const unsigned char _binary_baked_assets_plank_png_end[];
extern "C" const unsigned char _binary_baked_assets_plank_n_png_start[];
extern "C" const unsigned char _binary_baked_assets_plank_n_png_end[];
extern "C" const unsigned char _binary_baked_assets_dark_wood_png_start[];
extern "C" const unsigned char _binary_baked_assets_dark_wood_png_end[];
extern "C" const unsigned char _binary_baked_assets_rind_png_start[];
extern "C" const unsigned char _binary_baked_assets_rind_png_end[];
extern "C" const unsigned char _binary_baked_assets_rind_n_png_start[];
extern "C" const unsigned char _binary_baked_assets_rind_n_png_end[];
extern "C" const unsigned char _binary_baked_assets_icons_png_start[];
extern "C" const unsigned char _binary_baked_assets_icons_png_end[];
extern "C" const unsigned char _binary_baked_assets_icons_n_png_start[];
extern "C" const unsigned char _binary_baked_assets_icons_n_png_end[];
extern "C" const unsigned char _binary_baked_assets_fur_png_start[];
extern "C" const unsigned char _binary_baked_assets_fur_png_end[];
extern "C" const unsigned char _binary_baked_assets_fur_n_png_start[];
extern "C" const unsigned char _binary_baked_assets_fur_n_png_end[];

static const BakedResEntry kEntries[] = {
    { "cheese_face", _binary_baked_assets_cheese_face_png_start, (size_t)(_binary_baked_assets_cheese_face_png_end - _binary_baked_assets_cheese_face_png_start) },
    { "cheese_face_n", _binary_baked_assets_cheese_face_n_png_start, (size_t)(_binary_baked_assets_cheese_face_n_png_end - _binary_baked_assets_cheese_face_n_png_start) },
    { "cheese_band", _binary_baked_assets_cheese_band_png_start, (size_t)(_binary_baked_assets_cheese_band_png_end - _binary_baked_assets_cheese_band_png_start) },
    { "cheese_band_n", _binary_baked_assets_cheese_band_n_png_start, (size_t)(_binary_baked_assets_cheese_band_n_png_end - _binary_baked_assets_cheese_band_n_png_start) },
    { "plank", _binary_baked_assets_plank_png_start, (size_t)(_binary_baked_assets_plank_png_end - _binary_baked_assets_plank_png_start) },
    { "plank_n", _binary_baked_assets_plank_n_png_start, (size_t)(_binary_baked_assets_plank_n_png_end - _binary_baked_assets_plank_n_png_start) },
    { "dark_wood", _binary_baked_assets_dark_wood_png_start, (size_t)(_binary_baked_assets_dark_wood_png_end - _binary_baked_assets_dark_wood_png_start) },
    { "rind", _binary_baked_assets_rind_png_start, (size_t)(_binary_baked_assets_rind_png_end - _binary_baked_assets_rind_png_start) },
    { "rind_n", _binary_baked_assets_rind_n_png_start, (size_t)(_binary_baked_assets_rind_n_png_end - _binary_baked_assets_rind_n_png_start) },
    { "icons", _binary_baked_assets_icons_png_start, (size_t)(_binary_baked_assets_icons_png_end - _binary_baked_assets_icons_png_start) },
    { "icons_n", _binary_baked_assets_icons_n_png_start, (size_t)(_binary_baked_assets_icons_n_png_end - _binary_baked_assets_icons_n_png_start) },
    { "fur", _binary_baked_assets_fur_png_start, (size_t)(_binary_baked_assets_fur_png_end - _binary_baked_assets_fur_png_start) },
    { "fur_n", _binary_baked_assets_fur_n_png_start, (size_t)(_binary_baked_assets_fur_n_png_end - _binary_baked_assets_fur_n_png_start) },
};
const BakedResEntry* GetBakedResources(int& outCount) { outCount = (int)(sizeof(kEntries)/sizeof(kEntries[0])); return kEntries; }
