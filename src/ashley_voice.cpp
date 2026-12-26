#include "ashley_voice.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <vector>

namespace {
// The bank follows the native ADPCM clock, including seeks, pitch changes,
// stream refills and pauses. Its sparse index uses the original disc audio.
#pragma pack(push, 1)
struct Block { uint64_t source; uint8_t audio[36]; };
struct Anchor { uint64_t source; uint32_t index; };
#pragma pack(pop)
static_assert(sizeof(Block) == 44 && sizeof(Anchor) == 12);
std::vector<Block> blocks;
std::vector<Anchor> anchors;
struct Cursor {
    uint32_t binding = 0, address = 0, index = UINT32_MAX;
};
// The last decoder belongs to the independent cutscene recovery channel.
std::array<Cursor, 257> cursors;

uint64_t fingerprint(const uint8_t *bytes) {
    uint64_t hash = 14695981039346656037ull;
    for (int i = 0; i < 36; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ull;
    return hash;
}
}

bool loadAshleyVoice() {
    std::ifstream file("media/costumes/ashley-voice.akv", std::ios::binary | std::ios::ate);
    if (!file) return false;
    const auto bytes = file.tellg();
    file.seekg(0);
    uint32_t header[3]{};
    if (!file.read(reinterpret_cast<char *>(header), sizeof(header)) ||
        header[0] != 0x31564b41 || header[1] == 0 || header[2] == 0 ||
        header[2] > header[1] || header[1] > 2000000 ||
        bytes != std::streamoff(sizeof(header) + uint64_t(header[1]) * sizeof(Block) +
                                 uint64_t(header[2]) * sizeof(Anchor))) return false;
    std::vector<Block> data(header[1]);
    std::vector<Anchor> index(header[2]);
    if (!file.read(reinterpret_cast<char *>(data.data()), data.size() * sizeof(Block)) ||
        !file.read(reinterpret_cast<char *>(index.data()), index.size() * sizeof(Anchor))) return false;
    for (size_t i = 0; i < index.size(); ++i)
        if (index[i].index >= data.size() || data[index[i].index].source != index[i].source ||
            (i && index[i-1].source >= index[i].source)) return false;
    blocks.swap(data);
    anchors.swap(index);
    return true;
}

bool replaceAshleyBlock(unsigned slot, uint32_t binding, uint32_t address, uint8_t *block) {
    auto &cursor = cursors[slot];
    const uint64_t hash = fingerprint(block);
    uint32_t i = cursor.index;
    if (cursor.binding == binding && i < blocks.size()) {
        if (address != cursor.address || blocks[i].source != hash) ++i;
    } else i = UINT32_MAX;
    if (i >= blocks.size() || blocks[i].source != hash) {
        auto it = std::lower_bound(anchors.begin(), anchors.end(), hash,
            [](const Anchor &a, uint64_t key) { return a.source < key; });
        if (it == anchors.end() || it->source != hash) {
            cursor.index = UINT32_MAX;
            return false;
        }
        i = it->index;
    }
    cursor = {binding, address, i};
    std::memcpy(block, blocks[i].audio, 36);
    return true;
}
