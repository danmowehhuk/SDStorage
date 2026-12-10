#include "../hal/FlashStr.h"
#include "FileChecksum.h"

namespace {

  // The CRC of each 4-bit value. Two lookups a byte are about four times
  // faster on AVR than eight shifts, for 64 bytes of flash instead of the
  // usual 256-entry table's 1 KB.
  const uint32_t NIBBLE_CRCS[16] PROGMEM = {
    0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC,
    0x76DC4190, 0x6B6B51F4, 0x4DB26158, 0x5005713C,
    0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
    0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C
  };

  const uint8_t HEX_DIGITS = 8;

}

void FileChecksum::update(uint32_t* crc, uint8_t byte) {
  uint32_t c = *crc ^ byte;
  c = (c >> 4) ^ pgm_read_dword(&NIBBLE_CRCS[c & 0x0F]);
  c = (c >> 4) ^ pgm_read_dword(&NIBBLE_CRCS[c & 0x0F]);
  *crc = c;
}

void FileChecksum::formatTrailer(uint32_t crc, char* out) {
  uint32_t value = crc ^ INITIAL;
  out[0] = '\n';
  out[1] = '#';
  for (uint8_t i = 0; i < HEX_DIGITS; i++) {
    uint8_t digit = (value >> (4 * (HEX_DIGITS - 1 - i))) & 0x0F;
    out[2 + i] = digit < 10 ? '0' + digit : 'a' + digit - 10;
  }
  out[TRAILER_LENGTH - 1] = '\n';
  out[TRAILER_LENGTH] = '\0';
}

bool FileChecksum::trailerMatches(uint32_t crc, const char* trailer) {
  char expected[TRAILER_LENGTH + 1];
  formatTrailer(crc, expected);
  return memcmp(trailer, expected, TRAILER_LENGTH) == 0;
}

size_t ChecksumWriter::write(uint8_t byte) {
  FileChecksum::update(&_crc, byte);
  size_t written = _dest->write(byte);
  _written = _written && written == 1;
  return written;
}

bool ChecksumWriter::finish() {
  char trailer[FileChecksum::TRAILER_LENGTH + 1];
  FileChecksum::formatTrailer(_crc, trailer);
  for (uint8_t i = 0; i < FileChecksum::TRAILER_LENGTH; i++) {
    _written = _written && _dest->write((uint8_t)trailer[i]) == 1;
  }
  return _written;
}

void ChecksumReader::prime() {
  if (!_primed) {
    _primed = true;
    while (!_ended && _count < FileChecksum::TRAILER_LENGTH) {
      int c = _src->read();
      if (c < 0) {
        _ended = true;
      } else {
        _lookahead[_count++] = (char)c;
      }
    }
  }
}

int ChecksumReader::next() {
  prime();
  int c = -1;
  if (!_ended) {
    int incoming = _src->read();
    if (incoming < 0) {
      _ended = true;
    } else {
      c = (uint8_t)_lookahead[_head];
      _lookahead[_head] = (char)incoming;
      _head = (_head + 1) % FileChecksum::TRAILER_LENGTH;
      FileChecksum::update(&_crc, (uint8_t)c);
    }
  }
  return c;
}

int ChecksumReader::available() {
  prime();
  int result = 0;
  if (_peeked >= 0) {
    result = 1;
  } else if (!_ended) {
    result = _src->available();
  }
  return result;
}

int ChecksumReader::read() {
  int c = _peeked;
  if (c == NONE) {
    c = next();
  }
  _peeked = NONE;
  return c;
}

int ChecksumReader::peek() {
  if (_peeked == NONE) {
    _peeked = next();
  }
  return _peeked;
}

bool ChecksumReader::verify() {
  while (read() >= 0) {}
  bool valid = _count == FileChecksum::TRAILER_LENGTH;
  if (valid) {
    char trailer[FileChecksum::TRAILER_LENGTH];
    for (uint8_t i = 0; i < FileChecksum::TRAILER_LENGTH; i++) {
      trailer[i] = _lookahead[(_head + i) % FileChecksum::TRAILER_LENGTH];
    }
    valid = FileChecksum::trailerMatches(_crc, trailer);
  }
  return valid;
}
