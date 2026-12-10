#ifndef _SDStorageTestHelper_h
#define _SDStorageTestHelper_h


#ifndef NO_ARDUINO
#include <Arduino.h>
#endif
#include <Sequence.h>
#include <sdstorage/FileChecksum.h>
#include <sdstorage/FileHelper.h>
#include <sdstorage/IndexHelpers.h>
#include <sdstorage/Strings.h>
#include <sdstorage/Transaction.h>

using namespace SDStorageStrings;

class SDStorageTestHelper {

  public:
    // A malloc'd copy of text with a valid checksum trailer, as SDStorage
    // writes files. The caller frees it.
    char* withTrailer(const char* text) {
      size_t length = strlen(text);
      char* data = (char*)malloc(length + FileChecksum::TRAILER_LENGTH + 1);
      if (data) {
        uint32_t crc = FileChecksum::INITIAL;
        for (size_t i = 0; i < length; i++) {
          FileChecksum::update(&crc, (uint8_t)text[i]);
        }
        strcpy(data, text);
        FileChecksum::formatTrailer(crc, data + length);
      }
      return data;
    };
    char* withTrailer(const FlashStr* text) {
      char* ramText = strdup(text);
      char* data = ramText ? withTrailer(ramText) : nullptr;
      free(ramText);
      return data;
    };
    // Whether data is expectedContent followed by its valid trailer.
    bool hasValidTrailer(const char* data, const char* expectedContent) {
      char* expected = withTrailer(expectedContent);
      bool valid = data && expected && strcmp(data, expected) == 0;
      free(expected);
      return valid;
    };
    bool hasValidTrailer(const char* data, const FlashStr* expectedContent) {
      char* expected = strdup(expectedContent);
      bool valid = expected && hasValidTrailer(data, expected);
      free(expected);
      return valid;
    };
    // Whether data, whatever its content, ends with a trailer that matches it.
    bool endsWithValidTrailer(const char* data) {
      bool valid = false;
      if (data) {
        StringStream src(data);
        ChecksumReader reader(&src);
        valid = reader.verify();
      }
      return valid;
    };
    // As fsck() builds one from a commit file it finds. The caller deletes it.
    Transaction* txnFromFile(SDStorage* sdStorage, const char* txnFilename) {
      return new Transaction(&sdStorage->_fileHelper, txnFilename);
    };
    bool isCommitted(Transaction* txn) {
      return txn->_isCommitted;
    };
    bool canonicalFilename(SDStorage* sdStorage, FileHelper::Filename filename, char* buffer, size_t bufferSize) {
      return sdStorage->_fileHelper.canonicalFilename(filename, buffer, bufferSize);
    };
    char* getRootDir(SDStorage* sdStorage) {
      return sdStorage->_fileHelper.getRootDir();
    };
    char* getWorkDir(SDStorage* sdStorage) {
      return sdStorage->_fileHelper.getWorkDir();
    };
    char* getIdxDir(SDStorage* sdStorage) {
      return sdStorage->_fileHelper.getIdxDir();
    };
    bool isValidFAT16Filename(SDStorage* sdStorage, const FlashStr* filename) {
      char* fname = strdup(filename);
      bool result = sdStorage->_fileHelper.isValidFAT16Filename(fname);
      free(fname);
      return result;
    };
    bool getPathFromFilename(SDStorage* sdStorage, const FlashStr* filename, char* buffer, size_t bufferSize) {
      char* fname = strdup(filename);
      bool result = sdStorage->_fileHelper.getPathFromFilename(fname, buffer, bufferSize);
      free(fname);
      return result;
    };
    bool getFilenameFromFullName(SDStorage* sdStorage, const FlashStr* filename, char* buffer, size_t bufferSize) {
      char* fname = strdup(filename);
      bool result = sdStorage->_fileHelper.getFilenameFromFullName(fname, buffer, bufferSize);
      free(fname);
      return result;
    };
    bool getIndexFilename(SDStorage* sdStorage, Index idx, char* buffer, size_t bufferSize) {
      return sdStorage->_fileHelper.indexFilename(idx, buffer, bufferSize);
    };
    bool listDir(SDStorage* sdStorage, const char* dirName, StorageProvider::DirEntryFunction f,
                 void* capture, void* testState) {
      return sdStorage->_storageProvider._listDir(dirName, f, capture, testState);
    }
    bool applyChanges(SDStorage* sdStorage, Transaction* txn, bool loseUnappliable, void* testState) {
      return sdStorage->_txnManager->applyChanges(txn, loseUnappliable, testState);
    }
    bool didLoseFiles(SDStorage* sdStorage) {
      return sdStorage->_txnManager->didLoseFiles();
    }
    // Runs one of fsck()'s steps on its own. Each returns whether the work
    // dir is still clean.
    bool finishCommit(SDStorage* sdStorage, const char* name, void* testState) {
      SDStorage::RecoveryCapture capture(sdStorage, testState);
      SDStorage::finishCommit(name, false, &capture);
      return capture.clean;
    }
    bool removeLeftover(SDStorage* sdStorage, const char* name, void* testState) {
      SDStorage::RecoveryCapture capture(sdStorage, testState);
      SDStorage::removeLeftover(name, false, &capture);
      return capture.clean;
    }
    void resetRecoveryResult(SDStorage* sdStorage) {
      sdStorage->_recoveryResult = SDStorage::RecoveryResult::NONE;
    }
    bool removeTornWorkDirMove(SDStorage* sdStorage, void* testState) {
      return sdStorage->removeTornWorkDirMove(testState);
    }
    const char* getLostDir(SDStorage* sdStorage) {
      return sdStorage->_fileHelper.getLostDir();
    }
    char* getSeqDir(SDStorage* sdStorage) {
      return sdStorage->_fileHelper.getSeqDir();
    };
    bool getSequenceFilename(SDStorage* sdStorage, sdstorage::Sequence seq, char* buffer, size_t bufferSize) {
      return sdStorage->_fileHelper.sequenceFilename(seq, buffer, bufferSize);
    };
    FileHelper::Filename toFilename(const FlashStr* filename) {
      return FileHelper::Filename(filename);
    };
    bool toIndexLine(IndexEntry* entry, char* buffer, size_t bufferSize) {
      return IndexHelpers::toIndexLine(entry, buffer, bufferSize);
    };
    IndexEntry parseIndexEntry(const FlashStr* line) {
      char* l = strdup(line);  // this is a RAM copy of the flash string
      if (!l) return IndexEntry("");
      IndexEntry result = IndexHelpers::parseIndexEntry(l);
      free(l);
      return result;
    };
};


#endif
