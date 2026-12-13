#pragma once
#include <cstdint>
#include <vector>

#include "rangecoder.hpp"

namespace img {

// Imagem com poucas cores: em vez da cor, cada píxel guarda o número da cor na paleta.
struct IndexImage {
    int w = 0, h = 0, K = 0;        // K = número de cores da paleta
    std::vector<uint16_t> idx;      // um índice (0..K-1) por píxel
    std::vector<uint8_t> rgb;       // paleta reduzida a 8 bits por canal, usada só como contexto
};

void indexEncode(RangeEncoder& re, const IndexImage& im);

// Preenche im.idx. Antes de chamar, w, h, K e rgb têm de estar iguais aos do codificador.
void indexDecode(RangeDecoder& rd, IndexImage& im);

}
