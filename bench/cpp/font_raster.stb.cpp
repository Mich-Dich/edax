// output: not compared. stb_truetype's stbtt_GetGlyphSDF on the same font file, and its advance
// and kerning.
#define STB_TRUETYPE_IMPLEMENTATION
#include <stb/stb_truetype.h>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
int main() {
    std::ifstream in("library/std/text/fonts/DMSans-Regular.ttf", std::ios::binary);
    std::vector<unsigned char> file((std::istreambuf_iterator<char>(in)), {});
    stbtt_fontinfo font; stbtt_InitFont(&font, file.data(), 0);
    std::vector<int> glyphs;
    for (int c = 48; c < 123; ++c) if ((c >= 48 && c <= 57) || (c >= 65 && c <= 90) || c >= 97) glyphs.push_back(stbtt_FindGlyphIndex(&font, c));
    const float sizes[4] = {16, 24, 32, 48}; uint64_t rendered = 0;
    for (int round = 0; round < 5; ++round) for (int g : glyphs) for (float px : sizes) {
        int w = 0, h = 0, x = 0, y = 0;
        unsigned char* sdf = stbtt_GetGlyphSDF(&font, stbtt_ScaleForPixelHeight(&font, px), g, 4, 128, 128.0f / 4.0f, &w, &h, &x, &y);
        if (w > 0) ++rendered; stbtt_FreeSDF(sdf, nullptr);
    }
    double width = 0.0;
    for (int a : glyphs) for (int b : glyphs) { int adv, lsb; stbtt_GetGlyphHMetrics(&font, a, &adv, &lsb); width += adv + stbtt_GetGlyphKernAdvance(&font, a, b); }
    std::printf("%llu %zu\n", (unsigned long long)rendered, glyphs.size());
}
