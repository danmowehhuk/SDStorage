#ifndef _SDStorage_TransactionManager_h
#define _SDStorage_TransactionManager_h


#include "../Index.h"
#include "../Sequence.h"
#include "../hal/SDStorageHal.h"
#include "FileHelper.h"
#include "StorageProvider.h"
#include "Strings.h"
#include "Transaction.h"

// forward declared
class SDStorage;

static const char _SDSTORAGE_TOMBSTONE[]         PROGMEM = "{TOMBSTONE}";

class TransactionManager {

  public:
    TransactionManager(FileHelper* fileHelper, StorageProvider* storageProvider, void (*errFunction)() = nullptr):
        _errFunction(errFunction), _fileHelper(fileHelper), _storageProvider(storageProvider) {};

    // Disable moving and copying
    TransactionManager(TransactionManager&& other) = delete;
    TransactionManager& operator=(TransactionManager&& other) = delete;
    TransactionManager(const TransactionManager&) = delete;
    TransactionManager& operator=(const TransactionManager&) = delete;


  private:
    void (*_errFunction)();
    bool _lostFiles = false;
    // Set when a commit fails, so no transaction begins until fsck() has
    // finished or rolled it back.
    bool _commitUnfinished = false;
    FileHelper* _fileHelper;
    StorageProvider* _storageProvider;

    /*
     * Create a new transaction, locking the affected files
     */
    template <typename... Args>
    Transaction* beginTxn(const char* filename, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(const FlashStr* filename, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(sdstorage::Index idx, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(sdstorage::Sequence seq, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(void* testState, const char* filename, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(void* testState, const FlashStr* filename, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(void* testState, sdstorage::Index idx, Args... moreFilenames);
    template <typename... Args>
    Transaction* beginTxn(void* testState, sdstorage::Sequence seq, Args... moreFilenames);

    /*
     * Applies the transaction's changes and unlocks the files. If they can't
     * all be applied, the card is left for the next begin() to finish, and
     * beginTxn() returns nullptr until then.
     */
    bool commitTxn(Transaction* txn, void* testState = nullptr);

    /*
     * Cancels all the transaction's changes and unlocks the files.
     */
    bool abortTxn(Transaction* txn, void* testState = nullptr);

    /*
     * Recursive transaction helper methods to handle the variadic 'moreFilenames' argument
     */
    template <typename... Args>
    bool _beginTxn(Transaction* txn, void* testState, const char* filename, Args... moreFilenames);
    template <typename... Args>
    bool _beginTxn(Transaction* txn, void* testState, const FlashStr* filename, Args... moreFilenames);
    template <typename... Args>
    bool _beginTxn(Transaction* txn, void* testState, sdstorage::Index idx, Args... moreFilenames);
    template <typename... Args>
    bool _beginTxn(Transaction* txn, void* testState, sdstorage::Sequence seq, Args... moreFilenames);
    bool _beginTxn(Transaction* /*txn*/, void* /*testState*/) { return true; }; // termination case

    /*
     * Transaction helper methods
     */
    bool addFileToTxn(Transaction* txn, void* testState, const char* filename, bool isPmem = false);
    char* getTmpFilename(Transaction* txn, const char* filename, bool isPmem = false);
    // Returns the file this transaction should currently read as the
    // source of truth for `filename`: the transaction's own staged tmp
    // file if an earlier edit in *this* transaction already wrote one,
    // otherwise the original resolved filename. Returns nullptr if
    // `filename` isn't part of this transaction (mirrors getTmpFilename).
    char* getReadSource(Transaction* txn, const char* filename, void* testState, bool isPmem = false);

    // Returns true if this transaction has erased filename.
    bool isErased(Transaction* txn, const char* filename, bool isPmem = false);
    void cleanupTxn(Transaction* txn, void* testState = nullptr);
    // How many times each step of applying a commit is tried, and the wait
    // between tries: a card can fail an operation once and then succeed.
    static const uint8_t APPLY_ATTEMPTS = 3;
    static const uint16_t APPLY_RETRY_DELAY_MS = 50;

    // Applies a committed transaction's changes, retrying each one. Safe to
    // run again on a commit that was cut short.
    // Params:
    //   txn             - the committed transaction
    //   loseUnappliable - true to make a file whose change can't be applied
    //                     read as missing (see makeMissing()) and carry on with
    //                     the others; false to stop at the first change that
    //                     can't be applied
    //   testState       - the mock's state, in the test build
    // Returns true if every change was applied or its file made missing.
    bool applyChanges(Transaction* txn, bool loseUnappliable, void* testState = nullptr);

    // Whether the last applyChanges() made any file missing.
    bool didLoseFiles() const { return _lostFiles; }

    // Tries once to apply one change, checking first what an earlier try
    // left: the change may be done already, or half done.
    // Params:
    //   storageProvider - the card
    //   filename        - the file the change is to
    //   tmpFilename     - its new content, or the tombstone for a delete
    //   testState       - the mock's state, in the test build
    // Returns true if the change is applied.
    static bool applyChange(StorageProvider* storageProvider, const char* filename,
                            const char* tmpFilename, void* testState);

    // Makes a file whose change can't be applied read as missing, as
    // applyChange() does for a change, freeing its chain if it can. A file
    // that shares its chain with its tmp file, or that might, stays: removing
    // it could free the new data.
    // Returns true if the file is missing.
    static bool makeMissing(StorageProvider* storageProvider, const char* filename,
                            const char* tmpFilename, void* testState);
    bool finalizeTxn(Transaction* txn, bool autoCommit, bool success, void* testState);

    // For passing data in/out of Transaction-related lambda functions
    struct TransactionCapture {
      StorageProvider* storageProvider;
      void* ts;
      bool success = true;
      bool loseUnappliable = false;
      bool lostFiles = false;
      TransactionCapture(StorageProvider* storageProvider, void* testState):
          storageProvider(storageProvider), ts(testState) {};
    };

    friend class SDStorage;
    friend class IndexManager;
    friend class SequenceManager;
    friend class SimpleSDStorage;
    friend class SDStorageTestHelper;

};

using namespace SDStorageStrings;

template <typename... Args>
Transaction* TransactionManager::beginTxn(const char* filename, Args... moreFilenames) {
  return beginTxn((void*)1, filename, moreFilenames...);
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(const FlashStr* filename, Args... moreFilenames) {
  return beginTxn((void*)1, filename, moreFilenames...);
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(sdstorage::Index idx, Args... moreFilenames) {
  return beginTxn((void*)1, idx, moreFilenames...);
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(sdstorage::Sequence seq, Args... moreFilenames) {
  return beginTxn((void*)1, seq, moreFilenames...);
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(void* testState, const char* filename, Args... moreFilenames) {
  if (_commitUnfinished) {
#if defined(DEBUG)
    SDStorageHal::println(F("ERROR: TransactionManager::beginTxn - a failed commit awaits begin()"));
#endif
    return nullptr;
  }
  Transaction* txn = new Transaction(_fileHelper);
  bool success = false;
  do {
    if (!_beginTxn(txn, testState, filename, moreFilenames...)) break;
    char txnFilename[FileHelper::MAX_FILENAME_LENGTH];
    if (!txn->getFilename(txnFilename, FileHelper::MAX_FILENAME_LENGTH)) break;
    if (!_storageProvider->_writeTxnToStream(txnFilename, txn, testState)) break;
    success = true;
  } while (false);
  if (!success) {
    delete txn;
    txn = nullptr;
  }
  return txn;
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(void* testState, const FlashStr* filename, Args... moreFilenames) {
  char* filenameRAM = strdup(filename);
  Transaction* txn = beginTxn(testState, filenameRAM, moreFilenames...);
  free(filenameRAM);
  return txn;
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(void* testState, sdstorage::Index idx, Args... moreFilenames) {
  char filenameRAM[FileHelper::MAX_FILENAME_LENGTH];
  _fileHelper->indexFilename(idx, filenameRAM, FileHelper::MAX_FILENAME_LENGTH);
  Transaction* txn = beginTxn(testState, filenameRAM, moreFilenames...);
  return txn;
}

template <typename... Args>
Transaction* TransactionManager::beginTxn(void* testState, sdstorage::Sequence seq, Args... moreFilenames) {
  char filenameRAM[FileHelper::MAX_FILENAME_LENGTH];
  _fileHelper->sequenceFilename(seq, filenameRAM, FileHelper::MAX_FILENAME_LENGTH);
  Transaction* txn = beginTxn(testState, filenameRAM, moreFilenames...);
  return txn;
}

template <typename... Args>
bool TransactionManager::_beginTxn(Transaction* txn, void* testState, const char* filename, Args... moreFilenames) {
  if (!addFileToTxn(txn, testState, filename)) return false;
  return _beginTxn(txn, testState, moreFilenames...);
}

template <typename... Args>
bool TransactionManager::_beginTxn(Transaction* txn, void* testState, const FlashStr* filename, Args... moreFilenames) {
  char* filenameRAM = strdup(filename);
  bool result = _beginTxn(txn, testState, filenameRAM, moreFilenames...);
  free(filenameRAM);
  return result;
}

template <typename... Args>
bool TransactionManager::_beginTxn(Transaction* txn, void* testState, sdstorage::Index idx, Args... moreFilenames) {
  if (!idx.name) {
#if (defined(DEBUG))
    SDStorageHal::println(F("TransactionManager::beginTxn - index name cannot be empty"));
#endif
    return false;
  }
  char filenameRAM[FileHelper::MAX_FILENAME_LENGTH];
  _fileHelper->indexFilename(idx, filenameRAM, FileHelper::MAX_FILENAME_LENGTH);
  bool result = _beginTxn(txn, testState, filenameRAM, moreFilenames...);
  return result;
}

template <typename... Args>
bool TransactionManager::_beginTxn(Transaction* txn, void* testState, sdstorage::Sequence seq, Args... moreFilenames) {
  if (!seq.name) {
#if (defined(DEBUG))
    SDStorageHal::println(F("TransactionManager::beginTxn - sequence name cannot be empty"));
#endif
    return false;
  }
  char filenameRAM[FileHelper::MAX_FILENAME_LENGTH];
  _fileHelper->sequenceFilename(seq, filenameRAM, FileHelper::MAX_FILENAME_LENGTH);
  bool result = _beginTxn(txn, testState, filenameRAM, moreFilenames...);
  return result;
}


#endif