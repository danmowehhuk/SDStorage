#ifndef _MockSdFat_h
#define _MockSdFat_h


#ifndef NO_ARDUINO
#include <Arduino.h>
#else
#include <avr/pgmspace.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <StringStream.h>
#include "../../src/sdstorage/ChainSharing.h"
#include "../../src/sdstorage/FileStatus.h"

static const char _MOCK_TESTROOT[] PROGMEM = "TESTROOT";

// A read-only index file over a string, which can seek like a real file
// and counts the bytes read through it into *bytesRead.
class MockIndexFile : public Stream {
  public:
    MockIndexFile(const char* data, uint16_t* bytesRead):
        _data(data), _size(data ? strlen(data) : 0), _bytesRead(bytesRead) {};

    MockIndexFile(MockIndexFile&& other) = delete;
    MockIndexFile& operator=(MockIndexFile&& other) = delete;
    MockIndexFile(const MockIndexFile&) = delete;
    MockIndexFile& operator=(const MockIndexFile&) = delete;

    int available() override { return _size - _position; };

    int read() override {
      int c = -1;
      if (_position < _size) {
        c = static_cast<unsigned char>(_data[_position++]);
        (*_bytesRead)++;
      }
      return c;
    };

    int peek() { return _position < _size ? static_cast<unsigned char>(_data[_position]) : -1; };

    size_t write(uint8_t) override { return 0; };

    int availableForWrite() { return 0; };

    bool seek(uint32_t position) {
      bool success = position <= _size;
      if (success) {
        _position = position;
      }
      return success;
    };

    uint32_t position() { return _position; };
    uint32_t size() { return _size; };

  private:
    const char* _data;
    uint32_t _size;
    uint32_t _position = 0;
    uint16_t* _bytesRead;
};

class MockSdFat {

  public:
    MockSdFat() {};

    // Disable moving and copying
    MockSdFat(MockSdFat&& other) = delete;
    MockSdFat& operator=(MockSdFat&& other) = delete;
    MockSdFat(const MockSdFat&) = delete;
    MockSdFat& operator=(const MockSdFat&) = delete;

    // The CID register's size, as StorageProvider::CID_SIZE, which this
    // header comes before.
    static const uint8_t CID_SIZE = 16;

    struct TestState {
      uint8_t existsCallCount = 0;
      bool onExistsReturn[8] = { false };
      bool onExistsAlways = false;
      bool onExistsAlwaysReturn = false;
      bool onIsDirectoryReturn = false;
      bool onRemoveReturn = false;
      // Returned by the first removeReturnsCount calls to remove(), before
      // onRemoveReturn; likewise for rename().
      bool onRemoveReturns[8] = { false };
      uint8_t removeReturnsCount = 0;
      uint8_t removeCallCount = 0;
      bool onRenameReturns[8] = { false };
      uint8_t renameReturnsCount = 0;
      uint8_t renameCallCount = 0;
      // Returned by the first chainSharingReturnsCount calls to
      // getChainSharing(), before onChainSharingReturn.
      sdstorage::ChainSharing onChainSharingReturns[8] = { sdstorage::ChainSharing::SEPARATE };
      uint8_t chainSharingReturnsCount = 0;
      uint8_t chainSharingCallCount = 0;
      sdstorage::ChainSharing onChainSharingReturn = sdstorage::ChainSharing::SEPARATE;
      bool onRemoveEntryOnlyReturn = false;
      char* removeEntryOnlyCaptor = nullptr;
      // The names listDir() reports, one per line, a directory's ending in
      // '/'; nullptr is an empty directory.
      char* onListDirNames = nullptr;
      bool onRemoveTreeReturn = false;
      // The CID_SIZE bytes readCID() reports; nullptr fails, as a card
      // error does.
      const uint8_t* onReadCid = nullptr;
      uint8_t removeTreeCallCount = 0;
      bool onRenameReturn = false;
      uint8_t mkdirCallCount = 0;
      char* mkdirCaptor = nullptr;
      char* onLoadData = nullptr;
      char* onReadIdxData = nullptr;
      char* loadFilenameCaptor = nullptr;
      char* writeTxnFilenameCaptor = nullptr;
      char* removeCaptor = nullptr;
      char* removeTreeCaptor = nullptr;
      char* renameOldCaptor = nullptr;
      char* renameNewCaptor = nullptr;
      char* readIdxFilenameCaptor = nullptr;
      char* writeIdxFilenameCaptor = nullptr;
      // nullptr reads as a file that doesn't exist
      char* onReadTextData = nullptr;
      char* readTextFilenameCaptor = nullptr;
      char* writeTextFilenameCaptor = nullptr;
      bool onWriteTextFails = false;
      bool onWriteFileFails = false;
      // Makes loadFileStream() fail, as opening a file the card can't read does
      bool onLoadFileFails = false;
      // Makes findFile() report a card error instead of asking exists()
      bool onFindFileFails = false;
      // Makes readIndexFileStream() fail, as opening an index the card can't read does
      bool onReadIdxFails = false;
      // Makes readFailed() report that reading a file hit a card error
      bool onReadError = false;
      uint16_t idxBytesRead = 0;
      StringStream writeDataCaptor;
      StringStream writeTxnDataCaptor;
      StringStream writeIdxDataCaptor;
      StringStream writeTextDataCaptor;

      ~TestState() {
        if (mkdirCaptor) free(mkdirCaptor);
        if (onLoadData) free(onLoadData);
        if (loadFilenameCaptor) free(loadFilenameCaptor);
        if (onReadIdxData) free(onReadIdxData);
        if (writeTxnFilenameCaptor) free(writeTxnFilenameCaptor);
        if (removeCaptor) free(removeCaptor);
        if (removeTreeCaptor) free(removeTreeCaptor);
        if (renameOldCaptor) free(renameOldCaptor);
        if (renameNewCaptor) free(renameNewCaptor);
        if (readIdxFilenameCaptor) free(readIdxFilenameCaptor);
        if (writeIdxFilenameCaptor) free(writeIdxFilenameCaptor);
        if (onReadTextData) free(onReadTextData);
        if (removeEntryOnlyCaptor) free(removeEntryOnlyCaptor);
        if (onListDirNames) free(onListDirNames);
        removeEntryOnlyCaptor = nullptr;
        onListDirNames = nullptr;
        if (readTextFilenameCaptor) free(readTextFilenameCaptor);
        if (writeTextFilenameCaptor) free(writeTextFilenameCaptor);
        mkdirCaptor = nullptr;
        onLoadData = nullptr;
        onReadIdxData = nullptr;
        loadFilenameCaptor = nullptr;
        writeTxnFilenameCaptor = nullptr;
        removeCaptor = nullptr;
        removeTreeCaptor = nullptr;
        renameOldCaptor = nullptr;
        renameNewCaptor = nullptr;
        readIdxFilenameCaptor = nullptr;
        writeIdxFilenameCaptor = nullptr;
        onReadTextData = nullptr;
        readTextFilenameCaptor = nullptr;
        writeTextFilenameCaptor = nullptr;
      };
    };

    bool begin(uint8_t sdCsPin) { return true; };

    bool mkdir(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->mkdirCaptor) free(ts->mkdirCaptor);
      ts->mkdirCaptor = strdup(filename);
      ts->mkdirCallCount++;
      return true;
    };

    bool exists(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      bool result = false;
      if (ts->onExistsAlways) {
        result = ts->onExistsAlwaysReturn;
      } else {
        result = ts->onExistsReturn[ts->existsCallCount++];
      }
      return result;
    };

    bool readFailed(void* testState) {
      return static_cast<TestState*>(testState)->onReadError;
    };

    sdstorage::FileStatus findFile(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      sdstorage::FileStatus status = sdstorage::FileStatus::UNREADABLE;
      if (!ts->onFindFileFails) {
        status = exists(filename, testState) ? sdstorage::FileStatus::OK : sdstorage::FileStatus::MISSING;
      }
      return status;
    };

    bool remove(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->removeCaptor) free(ts->removeCaptor);
      ts->removeCaptor = nullptr;
      ts->removeCaptor = strdup(filename);
      uint8_t call = ts->removeCallCount++;
      return call < ts->removeReturnsCount ? ts->onRemoveReturns[call] : ts->onRemoveReturn;
    };

    bool removeTree(const char* dirName, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->removeTreeCaptor) free(ts->removeTreeCaptor);
      ts->removeTreeCaptor = strdup(dirName);
      ts->removeTreeCallCount++;
      return ts->onRemoveTreeReturn;
    };

    bool rename(const char* oldFilename, const char* newFilename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->renameOldCaptor) free(ts->renameOldCaptor);
      ts->renameOldCaptor = nullptr;
      ts->renameOldCaptor = strdup(oldFilename);
      if (ts->renameNewCaptor) free(ts->renameNewCaptor);
      ts->renameNewCaptor = nullptr;
      ts->renameNewCaptor = strdup(newFilename);
      uint8_t call = ts->renameCallCount++;
      return call < ts->renameReturnsCount ? ts->onRenameReturns[call] : ts->onRenameReturn;
    };

    sdstorage::ChainSharing getChainSharing(const char* /*filename*/, const char* /*otherFilename*/,
                                            void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      uint8_t call = ts->chainSharingCallCount++;
      return call < ts->chainSharingReturnsCount ? ts->onChainSharingReturns[call] : ts->onChainSharingReturn;
    };

    bool removeEntryOnly(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->removeEntryOnlyCaptor) free(ts->removeEntryOnlyCaptor);
      ts->removeEntryOnlyCaptor = strdup(filename);
      return ts->onRemoveEntryOnlyReturn;
    };

    bool readCID(uint8_t* cid, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      bool filled = ts->onReadCid != nullptr;
      if (filled) {
        memcpy(cid, ts->onReadCid, CID_SIZE);
      } else {
        // A failed read can still write into cid, as a driver that checks
        // the CRC after reading the bytes does.
        memset(cid, 0, CID_SIZE);
      }
      return filled;
    };

    bool listDir(const char* dirName, bool (*f)(const char*, bool, void*), void* capture,
                 void* testState) {
      (void)dirName;
      TestState* ts = static_cast<TestState*>(testState);
      bool more = true;
      for (const char* name = ts->onListDirNames; more && name && *name; ) {
        const char* end = strchr(name, '\n');
        size_t length = end ? static_cast<size_t>(end - name) : strlen(name);
        const char* next = end ? end + 1 : name + length;
        bool isDir = length > 0 && name[length - 1] == '/';
        if (isDir) {
          length--;
        }
        char entry[13];
        if (length >= sizeof(entry)) {
          length = sizeof(entry) - 1;
        }
        memcpy(entry, name, length);
        entry[length] = '\0';
        more = f(entry, isDir, capture);
        name = next;
      }
      return true;
    };

    Stream* loadFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->loadFilenameCaptor) free(ts->loadFilenameCaptor);
      ts->loadFilenameCaptor = nullptr;
      ts->loadFilenameCaptor = strdup(filename);
      return ts->onLoadFileFails ? nullptr : new StringStream(ts->onLoadData);
    };

    bool isDirectory(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      return ts->onIsDirectoryReturn;
    };

    Stream* writeFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      return ts->onWriteFileFails ? nullptr : &(ts->writeDataCaptor);
    };

    Stream* writeTxnFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->writeTxnFilenameCaptor) free(ts->writeTxnFilenameCaptor);
      ts->writeTxnFilenameCaptor = nullptr;
      ts->writeTxnFilenameCaptor = strdup(filename);
      return &(ts->writeTxnDataCaptor);
    };

    Stream* readIndexFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->readIdxFilenameCaptor) free(ts->readIdxFilenameCaptor);
      ts->readIdxFilenameCaptor = nullptr;
      ts->readIdxFilenameCaptor = strdup(filename);
      return ts->onReadIdxFails ? nullptr : new StringStream(ts->onReadIdxData);
    };

    // As readIndexFileStream(), but seekable. The caller deletes it.
    MockIndexFile* readIndexFile(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->readIdxFilenameCaptor) free(ts->readIdxFilenameCaptor);
      ts->readIdxFilenameCaptor = strdup(filename);
      return new MockIndexFile(ts->onReadIdxData, &ts->idxBytesRead);
    };

    // nullptr when onReadTextData is, as for a file that doesn't exist.
    // The caller deletes it.
    Stream* readTextFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->readTextFilenameCaptor) free(ts->readTextFilenameCaptor);
      ts->readTextFilenameCaptor = strdup(filename);
      return ts->onReadTextData ? new StringStream(ts->onReadTextData) : nullptr;
    };

    Stream* writeTextFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->writeTextFilenameCaptor) free(ts->writeTextFilenameCaptor);
      ts->writeTextFilenameCaptor = strdup(filename);
      return ts->onWriteTextFails ? nullptr : &(ts->writeTextDataCaptor);
    };

    Stream* writeIndexFileStream(const char* filename, void* testState) {
      TestState* ts = static_cast<TestState*>(testState);
      if (ts->writeIdxFilenameCaptor) free(ts->writeIdxFilenameCaptor);
      ts->writeIdxFilenameCaptor = nullptr;
      ts->writeIdxFilenameCaptor = strdup(filename);
      return &(ts->writeIdxDataCaptor);
    };

};


#endif