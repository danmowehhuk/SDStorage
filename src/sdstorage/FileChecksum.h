#ifndef _SDStorage_FileChecksum_h
#define _SDStorage_FileChecksum_h

#include <StreamableManager.h>
#include <stdint.h>

// The trailer every file SDStorage writes ends with: "\n#", the CRC-32
// (IEEE 802.3) of every byte before it as 8 lowercase hex digits, and "\n".
// A file without a well-formed, matching trailer is damaged.
class FileChecksum {

  public:
    static const uint8_t TRAILER_LENGTH = 11;
    static const uint32_t INITIAL = 0xFFFFFFFF;

    // Params:
    //   crc  - the running CRC, which starts at INITIAL; gets the byte added
    //   byte - the next byte
    static void update(uint32_t* crc, uint8_t byte);

    // Params:
    //   crc - the running CRC of every byte before the trailer
    //   out - gets the trailer, null-terminated; holds TRAILER_LENGTH + 1
    static void formatTrailer(uint32_t crc, char* out);

    // Params:
    //   crc     - the running CRC of every byte before the trailer
    //   trailer - TRAILER_LENGTH bytes, not null-terminated
    // Returns true if trailer is well formed and holds crc.
    static bool trailerMatches(uint32_t crc, const char* trailer);

};

// Passes every byte written to it on to another stream, then ends it with
// the trailer.
class ChecksumWriter : public Stream {

  public:
    explicit ChecksumWriter(Stream* dest): _dest(dest) {};

    ChecksumWriter(ChecksumWriter&& other) = delete;
    ChecksumWriter& operator=(ChecksumWriter&& other) = delete;
    ChecksumWriter(const ChecksumWriter&) = delete;
    ChecksumWriter& operator=(const ChecksumWriter&) = delete;

    size_t write(uint8_t byte) override;
    int availableForWrite() override { return _dest->availableForWrite(); };
    int available() override { return 0; };
    int read() override { return -1; };
    int peek() { return -1; };

    // Writes the trailer.
    // Returns true if every byte, the trailer's included, was written.
    bool finish();

  private:
    Stream* _dest;
    uint32_t _crc = FileChecksum::INITIAL;
    bool _written = true;

};

// Reads a file through its trailer: read() serves every byte before the
// trailer and never the trailer itself, so a parser never sees it.
class ChecksumReader : public Stream {

  public:
    explicit ChecksumReader(Stream* src): _src(src) {};

    ChecksumReader(ChecksumReader&& other) = delete;
    ChecksumReader& operator=(ChecksumReader&& other) = delete;
    ChecksumReader(const ChecksumReader&) = delete;
    ChecksumReader& operator=(const ChecksumReader&) = delete;

    int available() override;
    int read() override;
    int peek();
    size_t write(uint8_t) override { return 0; };
    int availableForWrite() override { return 0; };

    // Reads whatever is left, then checks the trailer.
    // Returns true if the file ends with a trailer that matches every byte
    // before it.
    bool verify();

  private:
    static const int NONE = -2;

    Stream* _src;
    // The last TRAILER_LENGTH bytes read from _src, oldest at _head: the
    // trailer, once _src ends.
    char _lookahead[FileChecksum::TRAILER_LENGTH];
    uint8_t _head = 0;
    uint8_t _count = 0;
    bool _primed = false;
    bool _ended = false;
    int _peeked = NONE;
    uint32_t _crc = FileChecksum::INITIAL;

    void prime();
    int next();

};

// A seekable file seen without its trailer, for a binary search: size(),
// seek() and reads stop where the trailer starts. F has the file's
// size(), position(), seek(), read() and peek().
template <typename F>
class ContentBoundFile : public Stream {

  public:
    explicit ContentBoundFile(F& file): _file(file),
        _size(file.size() > FileChecksum::TRAILER_LENGTH ? file.size() - FileChecksum::TRAILER_LENGTH : 0),
        _position(file.position()) {};

    ContentBoundFile(ContentBoundFile&& other) = delete;
    ContentBoundFile& operator=(ContentBoundFile&& other) = delete;
    ContentBoundFile(const ContentBoundFile&) = delete;
    ContentBoundFile& operator=(const ContentBoundFile&) = delete;

    uint32_t size() { return _size; };
    uint32_t position() { return _position; };

    bool seek(uint32_t position) {
      bool moved = position <= _size && _file.seek(position);
      if (moved) {
        _position = position;
      }
      return moved;
    };

    int available() override {
      uint32_t left = _position < _size ? _size - _position : 0;
      return left > MAX_AVAILABLE ? MAX_AVAILABLE : (int)left;
    };

    int read() override {
      int c = _position < _size ? _file.read() : -1;
      if (c >= 0) {
        _position++;
      }
      return c;
    };

    int peek() { return _position < _size ? _file.peek() : -1; };
    size_t write(uint8_t) override { return 0; };
    int availableForWrite() override { return 0; };

  private:
    // int is 16 bits on AVR; callers only test for more
    static const int MAX_AVAILABLE = 0x7FFF;

    F& _file;
    uint32_t _size;
    // Kept here rather than asked of _file, which costs a call a byte
    uint32_t _position;

};

#endif
