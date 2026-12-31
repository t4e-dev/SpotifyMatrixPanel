#include "cover_image.h"

#include <JPEGDEC.h>

#include <cstring>
#include <initializer_list>
#include <memory>
#include <new>

namespace {

struct Accumulator {
  int width, height;
  uint32_t sum[COVER_SIZE * COVER_SIZE][3];
  uint32_t count[COVER_SIZE * COVER_SIZE];
};

int onBlock(JPEGDRAW *draw) {
  auto *acc = static_cast<Accumulator *>(draw->pUser);
  const auto *pixels = reinterpret_cast<const uint8_t *>(draw->pPixels);
  const bool gray = draw->iBpp == 8;
  for (int row = 0; row < draw->iHeight; row++) {
    const int y = draw->y + row;
    if (y >= acc->height) break;
    for (int col = 0; col < draw->iWidthUsed; col++) {
      const int x = draw->x + col;
      if (x >= acc->width) break;
      const uint8_t *p = pixels + (row * draw->iWidth + col) * (gray ? 1 : 4);
      const int target = (y * COVER_SIZE / acc->height) * COVER_SIZE + x * COVER_SIZE / acc->width;
      for (int c = 0; c < 3; c++) acc->sum[target][c] += p[gray ? 0 : c];
      acc->count[target]++;
    }
  }
  return 1;
}

}  // namespace

bool decodeCover(const uint8_t *jpeg, size_t length, uint8_t *rgb) {
  std::unique_ptr<JPEGDEC> decoder(new (std::nothrow) JPEGDEC);
  std::unique_ptr<Accumulator> acc(new (std::nothrow) Accumulator);
  if (!decoder || !acc) return false;
  memset(acc.get(), 0, sizeof(Accumulator));

  if (!decoder->openRAM(const_cast<uint8_t *>(jpeg), static_cast<int>(length), onBlock)) return false;
  acc->width = decoder->getWidth();
  acc->height = decoder->getHeight();
  // Progressive JPEGs liefert der Decoder nur in 1/8 Auflösung, zu kleine Bilder füllen das Raster nicht
  bool ok = acc->width >= COVER_SIZE && acc->height >= COVER_SIZE && decoder->getJPEGType() != JPEG_MODE_PROGRESSIVE;
  if (ok) {
    // Graustufen-JPEGs (Subsampling 0) gibt der Decoder nicht als RGB8888 aus
    decoder->setPixelType(decoder->getSubSample() == 0 ? EIGHT_BIT_GRAYSCALE : RGB8888);
    decoder->setUserPointer(acc.get());
    ok = decoder->decode(0, 0, 0) == 1;
  }
  decoder->close();
  if (!ok) return false;

  for (int i = 0; i < COVER_SIZE * COVER_SIZE; i++) {
    if (acc->count[i] == 0) return false;
    for (int c = 0; c < 3; c++) rgb[i * 3 + c] = (acc->sum[i][c] + acc->count[i] / 2) / acc->count[i];
  }
  return true;
}

void roundCorners(uint8_t *rgb) {
  constexpr int INSET[] = {2, 1};  // dunkle Pixel je Zeile, von der Ecke aus
  for (int row = 0; row < 2; row++) {
    for (int col = 0; col < INSET[row]; col++) {
      for (const int y : {row, COVER_SIZE - 1 - row}) {
        for (const int x : {col, COVER_SIZE - 1 - col}) memset(rgb + (y * COVER_SIZE + x) * 3, 0, 3);
      }
    }
  }
}
