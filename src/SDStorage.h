/*

  SDStorage.h

  SD card storage manager for StreamableDTOs with index and transaction support

  Copyright (c) 2025, Dan Mowehhuk (danmowehhuk@gmail.com)
  All rights reserved.

*/

#ifndef _SDStorage_h
#define _SDStorage_h


#include "Index.h"
#include "Sequence.h"
#include "hal/FlashStr.h"
#include <StreamableDTO.h>
#include <StreamableManager.h>
#include "sdstorage/FileHelper.h"
#include "sdstorage/FileStatus.h"
#include "sdstorage/IndexManager.h"
#include "sdstorage/SequenceManager.h"
#include "sdstorage/SimpleSDStorage.h"
#include "sdstorage/Transaction.h"
#include "sdstorage/TransactionManager.h"
#include "sdstorage/StorageProvider.h"
#include "sdstorage/Strings.h"

/*
 * NOTE: SDStorage uses FAT16 file system format. File names must be 8.3 format
 *       and directories must be 8 or fewer characters. All other FAT16 file 
 *       naming rules apply as well.
 */

class SDStorage {

  public:
    /*
     * sdCsPin - SPI chip select pin for SD card
     * rootDir - A base directory for all SDStorage operations; e.g. "/ARDUINO"
     * isRootDirPmem - does rootDir point to PROGMEM?
     * errFunction - A function to call when an unrecoverable error occurs, so 
     *        the caller may display a message and/or halt the system. An 
     *        example of an unrecoverable error would be if a transaction
     *        commit or abort fails for some reason (like the card was yanked)
     *        and to continue would leave files in an inconsistent state.
     *
     * Note that if a transaction is not completed because of power loss,
     * it will be cleaned up the next time begin() is called, which will perform
     * a cleanup of the work directory, applying any finalized transactions
     * and rolling back any others.
     */
    SDStorage(uint8_t sdCsPin, const char* rootDir, bool isRootDirPmem = false, void (*errFunction)() = nullptr):
          _errFunction(errFunction), _fileHelper(rootDir, isRootDirPmem), _storageProvider(sdCsPin),
          _txnManager(new TransactionManager(&_fileHelper, &_storageProvider, errFunction)),
          _simpleStorage(&_fileHelper, &_storageProvider, _txnManager) {
        _idxManager = new IndexManager(&_fileHelper, &_storageProvider, _txnManager);
        _seqManager = new SequenceManager(&_fileHelper, &_storageProvider, _txnManager, _errFunction);
    };
    SDStorage(uint8_t sdCsPin, const char* rootDir, void (*errFunction)() = nullptr): 
          SDStorage(sdCsPin, rootDir, false, errFunction) {};
    SDStorage(uint8_t sdCsPin, const FlashStr* rootDir, void (*errFunction)() = nullptr):
          SDStorage(sdCsPin, reinterpret_cast<const char*>(rootDir), true, errFunction) {};
    SDStorage() = delete;
    ~SDStorage() {
      if (_txnManager) delete _txnManager;
      if (_idxManager) delete _idxManager;
      if (_seqManager) delete _seqManager;
    }

    // Disable moving and copying
    SDStorage(SDStorage&& other) = delete;
    SDStorage& operator=(SDStorage&& other) = delete;
    SDStorage(const SDStorage&) = delete;
    SDStorage& operator=(const SDStorage&) = delete;

    // What begin() did about saves that a reset or power loss interrupted,
    // in order of severity.
    enum class RecoveryResult : uint8_t {
      NONE,              // nothing was left to recover
      ROLLED_BACK,       // an unfinished transaction was rolled back
      FINISHED_COMMITS,  // interrupted commits were finished
      LOST_FILES,        // a commit's change couldn't be applied, so its file
                         // is now missing
      MOVED_WORK_DIR     // the work dir couldn't be cleaned up, so it moved
                         // into the lost-and-found dir: the card is damaged
    };

    /*
     * Initialize the SDStorage system, creating the root directory and
     * other working directories if they don't exist. Also finishes commits
     * that a reset or power loss interrupted and rolls back everything else
     * left in the work dir; getRecoveryResult() says what it did. A work dir
     * that can't be cleaned up moves into ~LOST under the root, which
     * SDStorage never deletes from. Returns false if the root dir is invalid,
     * the card can't be mounted, the working directories can't be made, or
     * a work dir that can't be cleaned up can't be moved into ~LOST either
     * (as when ~LOST/1 to ~LOST/999 all exist).
     */
    bool begin(void* testState = nullptr);

    // What the last begin() recovered.
    RecoveryResult getRecoveryResult() const { return _recoveryResult; }

    /*
     * Deletes everything under the root directory except ~LOST, then
     * recreates the working directories. Meant for test suites
     * that start from a known state; call it after begin(), with no
     * transaction open. Returns false if any of this fails.
     */
    bool purge(void* testState = nullptr);

    /*
     * FILE OPERATIONS
     *
     * The following prepend the path with the root directory if necessary
     */
    bool mkdir(const char* dirName, bool isDirNamePmem = false, void* testState = nullptr);
    bool mkdir(const FlashStr* dirName, void* testState = nullptr);
    bool mkdir_P(const char* dirName, void* testState = nullptr);

    // Loads a DTO from a file. In a transaction that has already written
    // the file, it loads the transaction's copy.
    // Params:
    //   filename       - the file's name
    //   dto            - gets the file's contents: untouched if MISSING or
    //                    UNREADABLE, and not to be trusted if DAMAGED or
    //                    REJECTED
    //   isFilenamePmem - whether filename is in PROGMEM
    //   testState      - the mock's state, in the test build
    //   txn            - the transaction to read through, or nullptr
    // Returns OK, MISSING, DAMAGED (its checksum line is missing or wrong),
    // REJECTED (it's whole but the DTO refused it) or UNREADABLE (a bad name,
    // a directory, or a card error; with SdFat a card error while finding
    // the file reads as MISSING).
    sdstorage::FileStatus load(const char* filename, StreamableDTO* dto, bool isFilenamePmem = false,
                               void* testState = nullptr, Transaction* txn = nullptr);
    sdstorage::FileStatus load(const FlashStr* filename, StreamableDTO* dto, void* testState = nullptr,
                               Transaction* txn = nullptr);

    bool save(const char* filename, StreamableDTO* dto, Transaction* txn = nullptr, bool isFilenamePmem = false);
    bool save(void* testState, const char* filename, StreamableDTO* dto, Transaction* txn = nullptr, bool isFilenamePmem = false);
    bool save(const FlashStr* filename, StreamableDTO* dto, Transaction* txn = nullptr);
    bool save(void* testState, const FlashStr* filename, StreamableDTO* dto, Transaction* txn = nullptr);
    bool exists(const char* filename, bool isFilenamePmem = false, void* testState = nullptr);
    bool exists(const FlashStr* filename, void* testState = nullptr);
    bool exists_P(const char* filename, void* testState = nullptr);
    bool erase(const char* filename, bool isFilenamePmem = false, Transaction* txn = nullptr);
    bool erase(const FlashStr* filename, Transaction* txn = nullptr);
    bool erase_P(const char* filename, Transaction* txn = nullptr);
    bool erase(void* testState, const char* filename, bool isFilenamePmem = false, Transaction* txn = nullptr);
    bool erase(void* testState, const FlashStr* filename, Transaction* txn = nullptr);
    bool erase_P(void* testState, const char* filename, Transaction* txn = nullptr);

    /*
     * Returns the API for small text files that need no transactions, such
     * as a setting with a default to fall back on (see SimpleSDStorage).
     */
    SimpleSDStorage* getSimpleSDStorage() { return &_simpleStorage; };

    // Called by listDir() for each entry.
    // Params:
    //   name    - the entry's name, without its directory
    //   isDir   - whether the entry is a directory
    //   context - what listDir() was given
    // Returns true to go on to the next entry, false to stop.
    typedef bool (*DirEntryFunction)(const char* name, bool isDir, void* context);

    // Calls f for each entry in a directory, one at a time, until f returns
    // false. The work and lost-and-found dirs are skipped. f may load, erase
    // or moveToLost() the entry it's given, and write files in other
    // directories.
    // Params:
    //   dirName       - the directory's name
    //   f             - called with each entry
    //   context       - passed to f
    //   isDirNamePmem - whether dirName is in PROGMEM
    //   testState     - the mock's state, in the test build
    // Returns false if the name is bad or the directory couldn't be read.
    bool listDir(const char* dirName, DirEntryFunction f, void* context, bool isDirNamePmem = false,
                 void* testState = nullptr);
    bool listDir(const FlashStr* dirName, DirEntryFunction f, void* context, void* testState = nullptr);

    // Moves a file into a new numbered dir in the lost-and-found dir, keeping
    // its name, for an app that finds it damaged. It copies the file, then
    // erases the original, so a cut part way leaves two separate copies.
    // SDStorage never calls it itself.
    // Params:
    //   filename       - the file's name
    //   isFilenamePmem - whether filename is in PROGMEM
    //   testState      - the mock's state, in the test build
    // Returns true if the file was copied and the original erased; false for
    // a bad name, a missing file or a directory, a full lost-and-found dir,
    // or a failed copy, which erases nothing.
    bool moveToLost(const char* filename, bool isFilenamePmem = false, void* testState = nullptr);
    bool moveToLost(const FlashStr* filename, void* testState = nullptr);

    static const uint8_t CID_SIZE = StorageProvider::CID_SIZE;

    // Reads the card's CID register, which the card's maker writes once: a
    // manufacturer id, a product name and revision, a serial number and a
    // date. The maker means it to be unique to the card, and formatting
    // doesn't change it.
    // Params:
    //   cid       - gets the CID_SIZE bytes, in the card's order (the
    //               manufacturer id first); left as it was on failure
    //   testState - the mock's state, in the test build
    // Returns true if cid was filled; false for nullptr, before begin(), or on
    // a card error.
    bool readCardCid(uint8_t cid[CID_SIZE], void* testState = nullptr);

    /*
     * INDEX OPERATIONS
     * 
     */
    bool idxUpsert(Index idx, IndexEntry* entry, Transaction* txn = nullptr) {
      return _idxManager->idxUpsert(idx, entry, txn);
    };
    bool idxUpsert(void* testState, Index idx, IndexEntry* entry, Transaction* txn = nullptr) {
      return _idxManager->idxUpsert(testState, idx, entry, txn);
    };
    bool idxRemove(Index idx, const char* key, Transaction* txn = nullptr) {
      return _idxManager->idxRemove(idx, key, txn);
    };
    bool idxRemove(void* testState, Index idx, const char* key, Transaction* txn = nullptr) {
      return _idxManager->idxRemove(testState, idx, key, txn);
    };
    bool idxRemove(Index idx, const FlashStr* key, Transaction* txn = nullptr) {
      char* ramKey = strdup(key);
      bool result = _idxManager->idxRemove(idx, ramKey, txn);
      free(ramKey);
      return result;
    };
    bool idxRemove(void* testState, Index idx, const FlashStr* key, Transaction* txn = nullptr) {
      char* ramKey = strdup(key);
      bool result = _idxManager->idxRemove(testState, idx, ramKey, txn);
      free(ramKey);
      return result;
    };
    bool idxRename(Index idx, const char* oldKey, const char* newKey, Transaction* txn = nullptr) {
      return _idxManager->idxRename(idx, oldKey, newKey, txn);
    };
    bool idxRename(void* testState, Index idx, const char* oldKey, const char* newKey, Transaction* txn = nullptr) {
      return _idxManager->idxRename(testState, idx, oldKey, newKey, txn);
    };
    bool idxRename(Index idx, const FlashStr* oldKey, const FlashStr* newKey, Transaction* txn = nullptr) {
      char* ramOldKey = strdup(oldKey);
      char* ramNewKey = strdup(newKey);
      bool result = _idxManager->idxRename(idx, ramOldKey, ramNewKey, txn);
      free(ramOldKey);
      free(ramNewKey);
      return result;
    };
    bool idxRename(void* testState, Index idx, const FlashStr* oldKey, const FlashStr* newKey, Transaction* txn = nullptr) {
      char* ramOldKey = strdup(oldKey);
      char* ramNewKey = strdup(newKey);
      bool result = _idxManager->idxRename(testState, idx, ramOldKey, ramNewKey, txn);
      free(ramOldKey);
      free(ramNewKey);
      return result;
    };
    bool idxLookup(Index idx, const char* key, char* buffer, size_t bufferSize, void* testState = nullptr) {
      return _idxManager->idxLookup(idx, key, buffer, bufferSize, testState);
    };
    bool idxLookup(Index idx, const FlashStr* key, char* buffer, size_t bufferSize, void* testState = nullptr) {
      char* ramKey = strdup(key);
      bool result = _idxManager->idxLookup(idx, ramKey, buffer, bufferSize, testState);
      free(ramKey);
      return result;
    };
    bool idxHasKey(Index idx, const char* key, void* testState = nullptr) {
      return _idxManager->idxHasKey(idx, key, testState);
    };
    bool idxHasKey(Index idx, const FlashStr* key, void* testState = nullptr) {
      char* ramKey = strdup(key);
      bool result = _idxManager->idxHasKey(idx, ramKey, testState);
      free(ramKey);
      return result;
    };

    // Reads a whole index and checks its checksum line. Lookups and searches
    // read only part of an index, so they don't.
    // Params:
    //   idx       - the index
    //   testState - the mock's state, in the test build
    // Returns OK, MISSING, DAMAGED, or UNREADABLE for a bad name or a file
    // the card couldn't open.
    sdstorage::FileStatus idxCheck(Index idx, void* testState = nullptr);

    // Replaces an index with an empty one, ignoring what it holds, so it can
    // be rebuilt with upserts in the same transaction.
    // Params:
    //   testState - the mock's state, in the test build
    //   idx       - the index
    //   txn       - the transaction to stage it in, or nullptr for its own
    // Returns true if the empty index was written.
    bool idxClear(Index idx, Transaction* txn = nullptr);
    bool idxClear(void* testState, Index idx, Transaction* txn = nullptr);

    bool idxPrefixSearch(Index idx, SearchResults* results, void* testState = nullptr) {
      return _idxManager->idxPrefixSearch(idx, results, testState);
    };


    /*
     * SEQUENCE OPERATIONS
     *
     * A sequence must be advanced with seqNext() (or explicitly given a
     * starting point with seqInit()) at least once before seqCurrent() is
     * called on it - reading a sequence that has never been touched is a
     * usage error and invokes errFunction, the same as any other
     * unrecoverable SDStorage error. seqNext() itself has no such
     * requirement: calling it on a brand-new sequence is exactly how a
     * sequence gets created, and its first call always returns 1.
     *
     * A damaged sequence file makes these calls fail (0 or false) without
     * calling errFunction; seqCheck() tells whether a file is damaged, and
     * seqInit() can set its value again.
     */
    uint64_t seqCurrent(Sequence seq, void* testState = nullptr) {
      return _seqManager->current(seq, testState);
    };
    uint64_t seqNext(Sequence seq, Transaction* txn = nullptr) {
      return seqNext(nullptr, seq, txn);
    };
    uint64_t seqNext(void* testState, Sequence seq, Transaction* txn = nullptr) {
      return _seqManager->next(testState, seq, txn);
    };
    bool seqCurrent(Sequence seq, char* out, SeqToString f, void* testState = nullptr) {
      return _seqManager->current(seq, out, f, testState);
    };
    /*
     * Returns the value the next seqNext() will return, without advancing
     * the sequence: 1 for a sequence that has never been written. Use it to
     * name a file after an id before beginning the transaction that takes
     * the id with seqNext(). It reads the committed value, so a value
     * staged by seqNext() in a still-open transaction isn't counted. Fails
     * (0 or false) like seqNext(), invoking errFunction for a sequence at
     * UINT64_MAX.
     */
    uint64_t seqPeekNext(Sequence seq, void* testState = nullptr) {
      return _seqManager->peekNext(seq, testState);
    };
    bool seqPeekNext(Sequence seq, char* out, SeqToString f, void* testState = nullptr) {
      return _seqManager->peekNext(seq, out, f, testState);
    };
    bool seqNext(Sequence seq, char* out, SeqToString f, Transaction* txn = nullptr) {
      return seqNext(nullptr, seq, out, f, txn);
    };
    bool seqNext(void* testState, Sequence seq, char* out, SeqToString f, Transaction* txn = nullptr) {
      return _seqManager->next(testState, seq, out, f, txn);
    };
    /*
     * Explicitly sets a sequence's starting value. Use this if a sequence
     * needs to start somewhere other than 1 (e.g. importing existing data).
     * initialValue must be >= 1 - 0 is reserved to mean "never initialized"
     * throughout this API. If a sequence is never explicitly initialized,
     * its first seqNext() call still bootstraps it to 1 automatically;
     * seqInit() is only needed to pick a different starting point.
     */
    bool seqInit(Sequence seq, uint64_t initialValue, Transaction* txn = nullptr) {
      return seqInit(nullptr, seq, initialValue, txn);
    };
    bool seqInit(void* testState, Sequence seq, uint64_t initialValue, Transaction* txn = nullptr) {
      return _seqManager->init(testState, seq, initialValue, txn);
    };

    // Reads a sequence's file and checks it, as idxCheck() does an index's.
    // A file holding 0, which no sequence stores, is DAMAGED.
    sdstorage::FileStatus seqCheck(Sequence seq, void* testState = nullptr);


    /*
     * TRANSACTION OPERATIONS
     *
     * Create a new transaction, locking the affected files. Filenames may be char* or F()-strings
     * or a mixture of both. Indexes and Sequences may also be provided. All will be converted to
     * absolute canonical filenames, the root directory prepended if necessary.
     *
     * NOTE: If a file, index, or sequence is added to a transaction, then the Transaction* MUST be
     *       passed to any write operation involving that file, index, or sequence. Otherwise,
     *       SDStorage will try to create an implicit transaction and hang because the other
     *       transaction is already holding a lock on the file, index, or sequence.
     */
    template <typename... Args>
    Transaction* beginTxn(const char* filename, Args... moreFilenames) {
      return _txnManager->beginTxn(filename, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(const FlashStr* filename, Args... moreFilenames) {
      return _txnManager->beginTxn(filename, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(Index idx, Args... moreFilenames) {
      return _txnManager->beginTxn(idx, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(Sequence seq, Args... moreFilenames) {
      return _txnManager->beginTxn(seq, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(void* testState, const char* filename, Args... moreFilenames) {
      return _txnManager->beginTxn(testState, filename, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(void* testState, const FlashStr* filename, Args... moreFilenames) {
      return _txnManager->beginTxn(testState, filename, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(void* testState, Index idx, Args... moreFilenames) {
      return _txnManager->beginTxn(testState, idx, moreFilenames...);
    };
    template <typename... Args>
    Transaction* beginTxn(void* testState, Sequence seq, Args... moreFilenames) {
      return _txnManager->beginTxn(testState, seq, moreFilenames...);
    };

    /*
     * Applies the transaction's changes and unlocks the files. Returns false
     * if they can't all be applied: errFunction is called, the card is left
     * for the next begin() to finish, and beginTxn() returns nullptr until
     * then.
     */
    bool commitTxn(Transaction* txn, void* testState = nullptr) {
      return _txnManager->commitTxn(txn, testState);
    };

    /*
     * Cancels all the transaction's changes and unlocks the files.
     */
    bool abortTxn(Transaction* txn, void* testState = nullptr) {
      return _txnManager->abortTxn(txn, testState);
    };

  private:

    friend class SDStorageTestHelper;

    void (*_errFunction)() = nullptr;
    FileHelper _fileHelper;
    StorageProvider _storageProvider;
    // Before _simpleStorage, which is made with it
    TransactionManager* _txnManager = nullptr;
    SimpleSDStorage _simpleStorage;
    IndexManager* _idxManager = nullptr;
    SequenceManager* _seqManager = nullptr;
    RecoveryResult _recoveryResult = RecoveryResult::NONE;

    // For passing data to fsck()'s and purge()'s directory callbacks.
    struct RecoveryCapture {
      SDStorage* storage;
      void* testState;
      bool clean = true;
      RecoveryCapture(SDStorage* storage, void* testState): storage(storage), testState(testState) {};
    };

    /*
     * Recovers what a reset or power loss interrupted: finishes the work dir's
     * commits, then removes everything else in it, rolling back unfinished
     * transactions. A work dir that can't be cleaned up moves into ~LOST.
     * Params:
     *   testState - the mock's state, in the test build
     * Returns false only if no work dir can be made.
     */
    bool fsck(void* testState);

    // Removes the work dir's entry if a move into ~LOST was cut short, which
    // leaves the work dir and a ~LOST/<n> sharing one directory.
    // Params:
    //   testState - the mock's state, in the test build
    // Returns false if it couldn't, or couldn't tell whether a move was cut
    // short.
    bool removeTornWorkDirMove(void* testState);

    // Renames the work dir to the lowest unused ~LOST/<n> and makes a new one.
    // Params:
    //   testState - the mock's state, in the test build
    // Returns false if either fails, or ~LOST is full (MAX_LOST_DIRS).
    bool moveWorkDirToLost(void* testState);

    // The lowest n from 1 with no ~LOST/<n>, or MAX_LOST_DIRS + 1 if all are used.
    uint16_t getLowestUnusedLostNumber(void* testState);

    // Writes ~LOST/<number>, or the work dir's entry name, as a full path.
    // Params:
    //   number or name - the entry
    //   buffer         - gets the path; FileHelper::MAX_FILENAME_LENGTH long
    // Returns false if the path doesn't fit.
    bool toLostPath(uint16_t number, char* buffer);
    bool toWorkPath(const char* name, char* buffer);
    void noteRecovery(RecoveryResult result);

    // For passing listDir()'s callback through StorageProvider::_listDir.
    struct ListCapture {
      SDStorage* storage;
      const char* dirName;
      DirEntryFunction f;
      void* context;
      ListCapture(SDStorage* storage, const char* dirName, DirEntryFunction f, void* context):
          storage(storage), dirName(dirName), f(f), context(context) {};
    };

    // listDir()'s callback, which skips the work and lost-and-found dirs.
    static bool listEntry(const char* name, bool isDir, void* capture);

    // fsck()'s and purge()'s directory callbacks (see StorageProvider::_listDir).
    static bool finishCommit(const char* name, bool isDir, void* capture);
    static bool removeLeftover(const char* name, bool isDir, void* capture);
    static bool removeWorkDirIfMovedInto(const char* name, bool isDir, void* capture);
    static bool removeUnlessLost(const char* name, bool isDir, void* capture);

    static const uint16_t MAX_LOST_DIRS = 999;
    // Creates the root and working directories that don't exist yet.
    bool createWorkingDirs(void* testState);

};


#endif
