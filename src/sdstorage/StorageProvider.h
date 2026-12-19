#ifndef _SDStorage_StorageProvider_h
#define _SDStorage_StorageProvider_h


#include <StreamableDTO.h>
#include <StreamableManager.h>
#if defined(__SDSTORAGE_TEST)
  #include "../../test/test-suite-sim/MockSdFat.h"
#elif defined(NO_ARDUINO)
  #include "../hal/File.h"
  #include <BareMetalHAL.h>
  #include "avr/fatfs/diskio.h"
  #include "avr/fatfs/ff.h"
  #include "avr/fatfs/ffext.h"
  #include "avr/fatfs/sdcard.h"
#else
  #include <SdFat.h>
#endif
#include "ChainSharing.h"
#include "FileStatus.h"
#include "Transaction.h"

class StorageProvider {

  public:
    StorageProvider(uint8_t sdCsPin): _sdCsPin(sdCsPin) {};

    // Disable moving and copying
    StorageProvider(StorageProvider&& other) = delete;
    StorageProvider& operator=(StorageProvider&& other) = delete;
    StorageProvider(const StorageProvider&) = delete;
    StorageProvider& operator=(const StorageProvider&) = delete;

    size_t getBufferSize() const { return _streams.getBufferSize(); };

  private:
    uint8_t _sdCsPin;         // SD card chip select pin
    StreamableManager _streams;
#if defined(__SDSTORAGE_TEST)
    MockSdFat _sd;
#elif defined(NO_ARDUINO)
    // Carries FatFs's ~512-byte window buffer as static RAM (FF_FS_TINY=1
    // in ffconf.h) - worth knowing for anyone considering a smaller AVR part.
    FATFS _fatfs;
#else
    SdFat _sd;
#endif

#if defined(NO_ARDUINO) && !defined(__SDSTORAGE_TEST)
    // Caller must have already called BareMetalHAL::spiBegin(sck, mosi,
    // miso) to configure the SPI bus - this only sets the chip-select
    // pin and mounts the filesystem over that already-configured bus.
    bool begin() {
      sdDiskSetCsPin(_sdCsPin);
      return f_mount(&_fatfs, "", 1) == FR_OK;
    }
#else
    bool begin() {
      return _sd.begin(_sdCsPin);
    }
#endif

    /*
     * Wrap the underlying calls to _sd so that a state capture object
     * can be passed to MockSdFat when testing
     */
    bool _exists(const char* filename, void* testState = nullptr);

    // Whether a file or directory exists, telling a card error apart from a
    // missing entry. SdFat can't, so there a card error reads as MISSING.
    // Params:
    //   filename  - the entry's absolute name
    //   testState - the mock's state, in the test build
    // Returns OK if it exists, MISSING, or UNREADABLE for a card error.
    sdstorage::FileStatus _findFile(const char* filename, void* testState = nullptr);
    bool _mkdir(const char* filename, void* testState = nullptr);
    // Loads a DTO from a file, checking its checksum line.
    // Params:
    //   filename  - the file's absolute name
    //   dto       - gets the file's contents
    //   testState - the mock's state, in the test build
    // Returns OK, DAMAGED (checked first, so damage that also upsets the DTO
    // reads as damage), REJECTED, or UNREADABLE if it couldn't be opened or
    // read, or is a directory.
    sdstorage::FileStatus _loadFromStream(const char* filename, StreamableDTO* dto, void* testState = nullptr);
    bool _writeToStream(const char* filename, StreamableDTO* dto, void* testState = nullptr);
    bool _writeTxnToStream(const char* filename, Transaction* txn, void* testState = nullptr);
    bool _isDir(const char* filename, void* testState = nullptr);
    bool _remove(const char* filename, void* testState = nullptr);
    // Removes dirName and everything in it; true if it doesn't exist.
    bool _removeTree(const char* dirName, void* testState = nullptr);
    bool _rename(const char* oldFilename, const char* newFilename, void* testState = nullptr);

    // Called by _listDir() for each entry.
    // Params:
    //   name    - the entry's name, without its directory
    //   isDir   - whether the entry is a directory
    //   capture - what _listDir() was given
    // Returns true to go on to the next entry, false to stop.
    typedef bool (*DirEntryFunction)(const char* name, bool isDir, void* capture);

    // Calls f for each entry in a directory, until f returns false. f may
    // remove the entry it's given.
    // Params:
    //   dirName   - the directory's absolute name
    //   f         - called with each entry
    //   capture   - passed to f
    //   testState - the mock's state, in the test build
    // Returns false if the directory couldn't be read.
    bool _listDir(const char* dirName, DirEntryFunction f, void* capture, void* testState = nullptr);

    // Whether two entries start at the same cluster, so they share one chain.
    // Params:
    //   filename      - one entry, file or directory
    //   otherFilename - the other
    //   testState     - the mock's state, in the test build
    // Returns SHARED, SEPARATE (an empty file shares nothing), or UNKNOWN if
    // either entry couldn't be read: a caller must then remove neither.
    sdstorage::ChainSharing _getChainSharing(const char* filename, const char* otherFilename,
                                             void* testState = nullptr);

    // Removes an entry, file or directory, and leaves its cluster chain
    // allocated, for an entry that shares its chain with another. SdFat can't,
    // so it always returns false there.
    bool _removeEntryOnly(const char* filename, void* testState = nullptr);

    static const uint8_t CID_SIZE = 16;

    // Reads the card's CID register.
    // Params:
    //   cid       - gets the register's CID_SIZE bytes; left as it was on failure
    //   testState - the mock's state, in the test build
    // Returns true if cid was filled; false before begin() or on a card error.
    bool _readCardCid(uint8_t* cid, void* testState = nullptr);

    // Reads a whole file through its checksum line, without parsing it.
    // Params:
    //   filename  - the file's absolute name
    //   testState - the mock's state, in the test build; the mock reads it as
    //               an index
    // Returns OK, DAMAGED, or UNREADABLE if it couldn't be opened.
    sdstorage::FileStatus _checkFile(const char* filename, void* testState = nullptr);

    // Whether reading a file hit a card error. A read error ends a read like
    // the end of the file, so a whole-file read asks this before calling the
    // file damaged.
    // Params:
    //   file      - the open file, which _loadFromStream() or _checkFile() read
    //   testState - the mock's state, in the test build
    bool _hadReadError(Stream* file, void* testState = nullptr);

    // Replaces an index file with one line, or none.
    // Params:
    //   indexFilename - the index file's absolute name
    //   line          - the line, without its newline; nullptr for an empty
    //                   index
    //   testState     - the mock's state, in the test build
    // Returns true if the index was written, false otherwise.
    bool _writeNewIndex(const char* indexFilename, const char* line, void* testState = nullptr);

    // Copies a file's bytes as they are, checksum line and all.
    // Params:
    //   filename    - the file's absolute name
    //   newFilename - the copy's absolute name; replaced if it exists
    //   testState   - the mock's state, in the test build; the mock reads and
    //                 writes text streams
    // Returns true if every byte was read and written.
    bool _copyFile(const char* filename, const char* newFilename, void* testState = nullptr);

    // Reads a whole file as text.
    // Params:
    //   filename   - the file's absolute name
    //   buffer     - gets the file's text, null-terminated; empty if the
    //                read fails
    //   bufferSize - buffer's size, at least 1
    //   testState  - the mock's state, in the test build
    // Returns true if the file was read, false if it couldn't be opened or
    // read, is a directory, or doesn't fit in buffer.
    bool _readText(const char* filename, char* buffer, size_t bufferSize, void* testState = nullptr);

    // Replaces a file's contents with text, creating the file if needed.
    // Params:
    //   filename  - the file's absolute name
    //   text      - the file's new contents
    //   testState - the mock's state, in the test build
    // Returns true if the text was written, false otherwise.
    bool _writeText(const char* filename, const char* text, void* testState = nullptr);

    // Rewrites an index into another file through a filter, dropping repeated
    // keys.
    // Params:
    //   indexFilename     - the index file's absolute name
    //   tmpFilename       - the file to write
    //   filter            - called with each line
    //   statePtr          - passed to filter
    //   lineAtEnd         - a line to write after the others, without its
    //                       newline; nullptr for none
    //   lineAlreadyPlaced - read once filter is done: if true, lineAtEnd isn't
    //                       written. nullptr writes it.
    //   testState         - the mock's state, in the test build
    // Returns false if the index couldn't be read or written, fails its
    // checksum, or filter stopped the rewrite: tmpFilename is then incomplete
    // and must not be used.
    bool _updateIndex(const char* indexFilename, const char* tmpFilename,
          StreamableManager::FilterFunction filter, void* statePtr,
          const char* lineAtEnd, const bool* lineAlreadyPlaced, void* testState = nullptr);

    // Pipes an index's lines through filter until the end of the index or
    // until filter returns false. A binary search skips the lines before
    // startKey, so the index must be sorted, as every index write keeps it.
    // filter may still see a few lines with smaller keys first.
    // Params:
    //   indexFilename - the index file's absolute name
    //   startKey      - the key to start from; "" starts from the first line
    //   filter        - called with each line from there on
    //   statePtr      - passed to filter
    //   testState     - the mock's state, in the test build
    // Returns true if the index was read, false if it couldn't be opened
    // or read.
    bool _scanIndexFrom(const char* indexFilename, const char* startKey,
          StreamableManager::FilterFunction filter, void* statePtr, void* testState = nullptr);

    // Once a search narrows an index down to this many bytes, it scans them
    // line by line. A smaller window is no faster on an ATmega2560: each
    // extra probe parses a line, costing about as much as the lines it saves.
    static const uint16_t SEARCH_WINDOW = 256;

    // The bytes _copyFile() reads before it writes them.
    static const uint8_t COPY_CHUNK_SIZE = 64;

    template <typename IndexFile>
    bool _scanIndexFileFrom(IndexFile& file, const char* startKey,
          StreamableManager::FilterFunction filter, void* statePtr);

    template <typename IndexFile>
    uint32_t _findSearchStart(IndexFile& file, const char* key);

    friend class SDStorage;
    friend class SDStorageTestHelper;
    friend class TransactionManager;
    friend class IndexManager;
    friend class SequenceManager;
    friend class SimpleSDStorage;

};


#endif