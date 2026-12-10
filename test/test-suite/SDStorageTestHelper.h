#ifndef _SDStorageTestHelper_h
#define _SDStorageTestHelper_h

#ifndef NO_ARDUINO
#include <Arduino.h>
#include <SdFat.h>
#endif
#include <SDStorage.h>
#include <sdstorage/Strings.h>


using namespace SDStorageStrings;

class SDStorageTestHelper {

  public:
#ifndef NO_ARDUINO
    SdFat* getSdFat(SDStorage* sdStorage) {
      return &(sdStorage->_storageProvider._sd);
    };
#endif
    FileHelper* getFileHelper(SDStorage* sdStorage) {
      return &(sdStorage->_fileHelper);
    };
    Transaction* newTransaction(SDStorage* sdStorage) {
      return new Transaction(getFileHelper(sdStorage));
    };
    void addToTxn(Transaction* txn, const char* filename) {
      txn->add(filename);
    };
    char* getTmpFilename(Transaction* txn, const char* filename) {
      return txn->getTmpFilename(filename);
    };
    bool getTxnFilename(Transaction* txn, char* buffer, size_t bufferSize) {
      return txn->getFilename(buffer, bufferSize);
    };
    void commit(Transaction* txn) {
      txn->setCommitted();
    };
    bool removeTree(SDStorage* sdStorage, const char* dirName) {
      return sdStorage->_storageProvider._removeTree(dirName);
    };
    bool doFsck(SDStorage* sdStorage) {
      return sdStorage->fsck(nullptr);
    };

};


#endif
