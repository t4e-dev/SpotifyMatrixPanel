#pragma once
#include <cstddef>
#include <cstdint>

constexpr int COVER_SIZE = 64;
constexpr size_t COVER_BYTES = COVER_SIZE * COVER_SIZE * 3;

// Dekodiert ein JPEG und mittelt es auf 64x64 RGB herunter. rgb muss COVER_BYTES groß sein.
bool decodeCover(const uint8_t *jpeg, size_t length, uint8_t *rgb);

// Rundet die Ecken ab, wie es die Spotify-Gestaltungsregeln verlangen
void roundCorners(uint8_t *rgb);
