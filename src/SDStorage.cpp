/*

  SDStorage.cpp

  SD card storage manager for StreamableDTOs with index and transaction support

  Copyright (c) 2025, Dan Mowehhuk (danmowehhuk@gmail.com)
  All rights reserved.

*/

#include "SDStorage.h"
#include "hal/SDStorageHal.h"
#include "sdstorage/Strings.h"

namespace {
  const char PATH_FORMAT[] PROGMEM = "%s/%s";
}

using namespace SDStorageStrings;

/*
 * see SDStorage.h
 */
bool SDStorage::begin(void* testState) {
  bool sdInit = false;
  _recoveryResult = RecoveryResult::NONE;
  do {
    // Check if there are any additional slashes after the leading '/'
    const char* secondSlash = strchr(_fileHelper.getRootDir() + 1, '/');
    if (secondSlash != nullptr) break; // Invalid root dir (subdirectories not allowed)
    if (!_storageProvider.begin()) break;
    if (!createWorkingDirs(testState)) break;
    if (!fsck(testState)) {
#if defined(DEBUG)
      SDStorageHal::println(F("SDStorage repair failed"));
#endif
      break;
    }
    sdInit = true;
  } while (false);
  return sdInit;
}

/*
 * see SDStorage.h
 */
bool SDStorage::purge(void* testState) {
  RecoveryCapture capture(this, testState);
  return _storageProvider._listDir(_fileHelper.getRootDir(), removeUnlessLost, &capture, testState)
      && capture.clean && createWorkingDirs(testState);
}

bool SDStorage::createWorkingDirs(void* testState) {
  const char* dirs[] = { _fileHelper.getRootDir(), _fileHelper.getIdxDir(),
                         _fileHelper.getWorkDir(), _fileHelper.getSeqDir() };
  for (const char* dir : dirs) {
    if (!_storageProvider._exists(dir, testState)
        && !_storageProvider._mkdir(dir, testState)) {
      return false;
    }
  }
  return true;
}

/*
 * Populates the DTO with data read from a file (after prepending the root dir
 * on the filename if necessary)
 */
sdstorage::FileStatus SDStorage::load(const char* filename, StreamableDTO* dto, bool isFilenamePmem,
                                     void* testState, Transaction* txn) {
  FileHelper::Filename fname(filename, isFilenamePmem);
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  sdstorage::FileStatus status = sdstorage::FileStatus::UNREADABLE;
  bool named = _fileHelper.canonicalFilename(fname, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH);
  if (named && txn != nullptr && _txnManager->isErased(txn, resolvedFilename)) {
    status = sdstorage::FileStatus::MISSING;
  } else if (named) {
    const char* readSource = resolvedFilename;
    if (txn != nullptr) {
      char* staged = _txnManager->getReadSource(txn, resolvedFilename, testState);
      if (staged) readSource = staged;
    }
    status = _storageProvider._findFile(readSource, testState);
    if (status == sdstorage::FileStatus::OK) {
      status = _storageProvider._loadFromStream(readSource, dto, testState);
    }
  }
  return status;
}

sdstorage::FileStatus SDStorage::load(const FlashStr* filename, StreamableDTO* dto, void* testState, Transaction* txn) {
  return load(reinterpret_cast<const char*>(filename), dto, true, testState, txn);
}

/*
 * Writes the DTO data with data to a file (after prepending the root dir on
 * the filename if necessary). If no transaction is provided, the write is
 * auto-committed.
 */
bool SDStorage::save(const char* filename, StreamableDTO* dto, Transaction* txn, bool isFilenamePmem) {
  return save(nullptr, filename, dto, txn, isFilenamePmem);
}

bool SDStorage::save(void* testState, const char* filename, StreamableDTO* dto, Transaction* txn, bool isFilenamePmem) {
  // Reading a newer format into old code is safe since StreamableDTO stores unrecognized
  // fields in a hashmap and can even pipe them, but any newer logic will be missing,
  // which could corrupt data, so do not save newer format dtos.
  if (dto->getTypeId() != -1 && (dto->getSerialVersion() < dto->getDeserializedVersion())) {
#if (defined(DEBUG))
    SDStorageHal::print(F("Cannot write v"));
    SDStorageHal::print(dto->getDeserializedVersion());
    SDStorageHal::print(F(" object with v"));
    SDStorageHal::print(dto->getSerialVersion());
    SDStorageHal::print(F(" custom DTO (typeId="));
    SDStorageHal::print(dto->getTypeId());
    SDStorageHal::println(F(")"));
#endif
    return false;
  }

  FileHelper::Filename fname(filename, isFilenamePmem);
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  bool result = false;
  bool implicitTx = false;
  do {
    if (!_fileHelper.canonicalFilename(fname, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH)) break;
    if (txn == nullptr) {
      // make an implicit, single-file transaction
      txn = beginTxn(testState, resolvedFilename);
      if (!txn) break;
      implicitTx = true;
    }
    char* tmpFilename = _txnManager->getTmpFilename(txn, resolvedFilename);  
    if (!tmpFilename || strlen(tmpFilename) == 0) break;
    if (!_storageProvider._writeToStream(tmpFilename, dto, testState)) break;
    result = true;
  } while (false);
  if (implicitTx) {
    // Commits, or aborts a failed write so its lock doesn't hang the next save
    result = _txnManager->finalizeTxn(txn, true, result, testState);
  }
  return result;
}

bool SDStorage::save(const FlashStr* filename, StreamableDTO* dto, Transaction* txn) {
  return save(nullptr, filename, dto, txn);
}

bool SDStorage::save(void* testState, const FlashStr* filename, StreamableDTO* dto, Transaction* txn) {
  return save(testState, reinterpret_cast<const char*>(filename), dto, txn, true);
}

/*
 * Returns true if the file exists (after prepending the root dir on the 
 * filename if necessary)
 */
bool SDStorage::exists(const char* filename, bool isFilenamePmem, void* testState) {
  FileHelper::Filename fname(filename, isFilenamePmem);
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  bool result = false;
  do {
    if (!_fileHelper.canonicalFilename(fname, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH)) break;
    if (!_storageProvider._exists(resolvedFilename, testState)) break;
    result = true;
  } while (false);
  return result;
}

bool SDStorage::exists(const FlashStr* filename, void* testState) {
  return exists(reinterpret_cast<const char*>(filename), true, testState);
}

bool SDStorage::exists_P(const char* filename, void* testState) {
  return exists(filename, true, testState);
}

/*
 * Deletes a file (after prepending the root dir on the filename if necessary).
 * If no transaction is provided, the write is auto-committed.
 */
bool SDStorage::erase(const char* filename, bool isFilenamePmem, Transaction* txn) {
  if (!filename) return false;
  return erase(nullptr, filename, isFilenamePmem, txn);
}

bool SDStorage::erase(const FlashStr* filename, Transaction* txn) {
  if (!filename) return false;
  return erase(nullptr, filename, txn);
}

bool SDStorage::erase_P(const char* filename, Transaction* txn) {
  if (!filename) return false;
  return erase(nullptr, filename, true, txn);
}

bool SDStorage::erase(void* testState, const char* filename, bool isFilenamePmem, Transaction* txn) {
  FileHelper::Filename fname(filename, isFilenamePmem);
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  bool result = false;
  do {
    if (!_fileHelper.canonicalFilename(fname, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH)) break;
    if (!_storageProvider._exists(resolvedFilename, testState)) break;

    if (txn) {
      char* tmpFilename = _txnManager->getTmpFilename(txn, resolvedFilename);
      if (!tmpFilename || strlen(tmpFilename) == 0) break;
      // In RAM, as the commit and abort code compare it with strcmp_P().
      char* tombstone = strdup_P(_SDSTORAGE_TOMBSTONE);
      txn->put(resolvedFilename, tombstone, false, false); // tombstone the filename
      free(tombstone);
      char txnFilename[FileHelper::MAX_FILENAME_LENGTH];
      if (!txn->getFilename(txnFilename, FileHelper::MAX_FILENAME_LENGTH)) break;
      if (!_storageProvider._writeTxnToStream(txnFilename, txn, testState)) break;
      result = true;

    } else if (!_storageProvider._remove(resolvedFilename, testState)) break;
    result = true;

  } while (false);
  return result;
}

bool SDStorage::erase(void* testState, const FlashStr* filename, Transaction* txn) {
  return erase(testState, reinterpret_cast<const char*>(filename), true, txn);
}

bool SDStorage::erase_P(void* testState, const char* filename, Transaction* txn) {
  return erase(testState, filename, true, txn);
}
/*
 * Creates a new directory (after prepending the root dir on the 
 * dirName if necessary). Returns true if successful.
 */
bool SDStorage::mkdir(const char* dirName, bool isDirNamePmem, void* testState) {
  FileHelper::Filename dname(dirName, isDirNamePmem);
  char resolvedName[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper.canonicalFilename(dname, resolvedName, FileHelper::MAX_FILENAME_LENGTH)) return false;
  return _storageProvider._mkdir(resolvedName, testState);
}

bool SDStorage::mkdir(const FlashStr* dirName, void* testState) {
  return mkdir(reinterpret_cast<const char*>(dirName), true, testState);
}

bool SDStorage::listDir(const char* dirName, DirEntryFunction f, void* context, bool isDirNamePmem,
                        void* testState) {
  char resolvedDir[FileHelper::MAX_FILENAME_LENGTH];
  bool named = false;
  if (f && dirName) {
    bool isRoot = isDirNamePmem ? strcmp_P("/", dirName) == 0 : strcmp(dirName, "/") == 0;
    named = isRoot ? strlen(_fileHelper.getRootDir()) < sizeof(resolvedDir)
        : _fileHelper.canonicalFilename(FileHelper::Filename(dirName, isDirNamePmem), resolvedDir,
                                        sizeof(resolvedDir));
    if (named && isRoot) {
      strcpy(resolvedDir, _fileHelper.getRootDir());
    }
  }
  ListCapture capture(this, resolvedDir, f, context);
  return named && _storageProvider._listDir(resolvedDir, listEntry, &capture, testState);
}

bool SDStorage::listEntry(const char* name, bool isDir, void* capture) {
  ListCapture* c = static_cast<ListCapture*>(capture);
  FileHelper& fileHelper = c->storage->_fileHelper;
  bool skipped = false;
  if (isDir) {
    char path[FileHelper::MAX_FILENAME_LENGTH];
    int n = snprintf_P(path, sizeof(path), PATH_FORMAT, c->dirName, name);
    skipped = n > 0 && n < static_cast<int>(sizeof(path))
        && (strcmp(path, fileHelper.getWorkDir()) == 0 || strcmp(path, fileHelper.getLostDir()) == 0);
  }
  return skipped || c->f(name, isDir, c->context);
}

bool SDStorage::listDir(const FlashStr* dirName, DirEntryFunction f, void* context, void* testState) {
  return listDir(reinterpret_cast<const char*>(dirName), f, context, true, testState);
}

bool SDStorage::moveToLost(const char* filename, bool isFilenamePmem, void* testState) {
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  char name[FileHelper::MAX_FILENAME_LENGTH];
  char lostPath[FileHelper::MAX_FILENAME_LENGTH];
  char copyPath[FileHelper::MAX_FILENAME_LENGTH];
  const char* lostDir = _fileHelper.getLostDir();
  bool moved = filename
      && _fileHelper.canonicalFilename(FileHelper::Filename(filename, isFilenamePmem), resolvedFilename,
                                       sizeof(resolvedFilename))
      && _storageProvider._findFile(resolvedFilename, testState) == sdstorage::FileStatus::OK
      && !_storageProvider._isDir(resolvedFilename, testState)
      && FileHelper::getFilenameFromFullName(resolvedFilename, name, sizeof(name));
  uint16_t number = moved ? getLowestUnusedLostNumber(testState) : MAX_LOST_DIRS + 1;
  moved = moved && number <= MAX_LOST_DIRS && toLostPath(number, lostPath);
  if (moved) {
    int n = snprintf_P(copyPath, sizeof(copyPath), PATH_FORMAT, lostPath, name);
    moved = n > 0 && n < static_cast<int>(sizeof(copyPath));
  }
  // A cut before the erase leaves two separate copies, never two entries on
  // one chain, as a rename cut short would
  moved = moved
      && (_storageProvider._exists(lostDir, testState) || _storageProvider._mkdir(lostDir, testState))
      && _storageProvider._mkdir(lostPath, testState)
      && _storageProvider._copyFile(resolvedFilename, copyPath, testState)
      && _storageProvider._remove(resolvedFilename, testState);
  return moved;
}

bool SDStorage::moveToLost(const FlashStr* filename, void* testState) {
  return moveToLost(reinterpret_cast<const char*>(filename), true, testState);
}

bool SDStorage::readCardCid(uint8_t cid[CID_SIZE], void* testState) {
  return cid && _storageProvider._readCardCid(cid, testState);
}

sdstorage::FileStatus SDStorage::idxCheck(Index idx, void* testState) {
  char idxFilename[FileHelper::MAX_FILENAME_LENGTH];
  sdstorage::FileStatus status = sdstorage::FileStatus::UNREADABLE;
  if (_fileHelper.indexFilename(idx, idxFilename, FileHelper::MAX_FILENAME_LENGTH)) {
    status = _storageProvider._findFile(idxFilename, testState);
    if (status == sdstorage::FileStatus::OK) {
      status = _storageProvider._checkFile(idxFilename, testState);
    }
  }
  return status;
}

bool SDStorage::idxClear(Index idx, Transaction* txn) {
  return idxClear(nullptr, idx, txn);
}

bool SDStorage::idxClear(void* testState, Index idx, Transaction* txn) {
  return _idxManager->idxClear(testState, idx, txn);
}

sdstorage::FileStatus SDStorage::seqCheck(Sequence seq, void* testState) {
  return _seqManager->check(seq, testState);
}

bool SDStorage::mkdir_P(const char* dirName, void* testState) {
  return mkdir(dirName, true, testState);
}


/******
 *
 * Recovery of what a reset or power loss interrupted, on begin()
 *
 ******/

namespace {
  const char LOST_PATH_FORMAT[] PROGMEM = "%s/%u";
  // ".txn", ".cmt", ".tmp" and ".tm2" are all this long.
  const size_t EXTENSION_LENGTH = 4;

  // Copies path into buffer with its extension swapped for extension, from
  // PROGMEM. False if path has no extension of that length.
  bool withExtension(const char* path, const char* extension, char* buffer, size_t bufferSize) {
    size_t length = strlen(path);
    bool swapped = length > EXTENSION_LENGTH && length < bufferSize
        && path[length - EXTENSION_LENGTH] == '.';
    if (swapped) {
      strcpy(buffer, path);
      strcpy_P(buffer + length - EXTENSION_LENGTH, extension);
    }
    return swapped;
  }

  bool hasExtension(const char* name, const char* extension) {
    char ext[EXTENSION_LENGTH + 1];
    strcpy_P(ext, extension);
    return endsWithIgnoreCase(name, ext);
  }
}

bool SDStorage::fsck(void* testState) {
  RecoveryCapture capture(this, testState);
  capture.clean = removeTornWorkDirMove(testState);
  // Commits first: removing the other files first would roll back a
  // finished commit's tmp files.
  if (capture.clean) {
    capture.clean = _storageProvider._listDir(_fileHelper.getWorkDir(), finishCommit, &capture, testState)
        && capture.clean;
  }
  if (capture.clean) {
    capture.clean = _storageProvider._listDir(_fileHelper.getWorkDir(), removeLeftover, &capture, testState)
        && capture.clean;
  }
  bool recovered = capture.clean || moveWorkDirToLost(testState);
  if (recovered) {
    _txnManager->_commitUnfinished = false;
  }
#if defined(DEBUG)
  if (!recovered) {
    SDStorageHal::println(F("ERROR: SDStorage::fsck() - no usable work dir"));
  }
#endif
  return recovered;
}

bool SDStorage::finishCommit(const char* name, bool isDir, void* capture) {
  RecoveryCapture* c = static_cast<RecoveryCapture*>(capture);
  SDStorage* s = c->storage;
  StorageProvider& sp = s->_storageProvider;
  char commitPath[FileHelper::MAX_FILENAME_LENGTH];
  char txnPath[FileHelper::MAX_FILENAME_LENGTH];
  if (!isDir && hasExtension(name, _SDSTORAGE_TXN_COMMIT_EXTSN)
      && s->toWorkPath(name, commitPath)
      && withExtension(commitPath, _SDSTORAGE_TXN_TX_EXTSN, txnPath, sizeof(txnPath))) {
#if defined(DEBUG)
    SDStorageHal::print(F("SDStorage::fsck() - finishing "));
    SDStorageHal::println(commitPath);
#endif
    // A rename to the commit name cut short leaves the .txn sharing its chain.
    // The commit file stays if that entry can't go alone, or if it can't tell,
    // so nothing frees a chain both might name.
    bool keepCommitFile = false;
    if (sp._exists(txnPath, c->testState)) {
      sdstorage::ChainSharing sharing = sp._getChainSharing(txnPath, commitPath, c->testState);
      keepCommitFile = sharing == sdstorage::ChainSharing::UNKNOWN
          || (sharing == sdstorage::ChainSharing::SHARED && !sp._removeEntryOnly(txnPath, c->testState));
    }
    Transaction* txn = new Transaction(&s->_fileHelper, commitPath);
    bool applied = sp._loadFromStream(commitPath, txn, c->testState) == sdstorage::FileStatus::OK
        && s->_txnManager->applyChanges(txn, true, c->testState);
    if (applied) {
      s->noteRecovery(s->_txnManager->didLoseFiles() ? RecoveryResult::LOST_FILES
                                                     : RecoveryResult::FINISHED_COMMITS);
    }
    if (applied && !keepCommitFile) {
      s->_txnManager->cleanupTxn(txn, c->testState);
    } else {
      delete txn;
    }
    c->clean = c->clean && applied && !keepCommitFile;
  }
  // Every commit gets its chance, even after one fails.
  return true;
}

bool SDStorage::removeLeftover(const char* name, bool /*isDir*/, void* capture) {
  RecoveryCapture* c = static_cast<RecoveryCapture*>(capture);
  SDStorage* s = c->storage;
  StorageProvider& sp = s->_storageProvider;
  char path[FileHelper::MAX_FILENAME_LENGTH];
  char twinPath[FileHelper::MAX_FILENAME_LENGTH];
  bool removed = s->toWorkPath(name, path);
  // A tmp file and its index scratch copy share a chain after a swap was cut
  // short; this entry goes alone, and the other frees the chain.
  const char* twinExtension = hasExtension(name, _SDSTORAGE_TXN_TMP_EXTSN) ? _SDSTORAGE_TXN_SCRATCH_EXTSN
      : hasExtension(name, _SDSTORAGE_TXN_SCRATCH_EXTSN) ? _SDSTORAGE_TXN_TMP_EXTSN : nullptr;
  bool hasTwin = removed && twinExtension && withExtension(path, twinExtension, twinPath, sizeof(twinPath))
      && sp._exists(twinPath, c->testState);
  sdstorage::ChainSharing sharing = hasTwin ? sp._getChainSharing(path, twinPath, c->testState)
                                            : sdstorage::ChainSharing::SEPARATE;
  if (hasExtension(name, _SDSTORAGE_TXN_COMMIT_EXTSN)) {
    // finishCommit() didn't list it, so it's kept for the next begin()
    removed = false;
  } else if (removed && sharing == sdstorage::ChainSharing::SHARED) {
    removed = sp._removeEntryOnly(path, c->testState);
  } else if (removed && sharing == sdstorage::ChainSharing::UNKNOWN) {
    // Removing it might free its twin's data
    removed = false;
  } else if (removed) {
    removed = false;
    for (uint8_t attempt = 0; !removed && attempt < TransactionManager::APPLY_ATTEMPTS; attempt++) {
      if (attempt > 0) {
        SDStorageHal::delay(TransactionManager::APPLY_RETRY_DELAY_MS);
      }
      removed = sp._remove(path, c->testState);
    }
  }
#if defined(DEBUG)
  if (!removed) {
    SDStorageHal::print(F("SDStorage::fsck() - couldn't remove "));
    SDStorageHal::println(name);
  }
#endif
  if (removed) {
    s->noteRecovery(RecoveryResult::ROLLED_BACK);
  }
  c->clean = removed;
  return removed;
}

bool SDStorage::removeTornWorkDirMove(void* testState) {
  RecoveryCapture capture(this, testState);
  const char* lostDir = _fileHelper.getLostDir();
  bool removed = !_storageProvider._exists(lostDir, testState)
      || (_storageProvider._listDir(lostDir, removeWorkDirIfMovedInto, &capture, testState) && capture.clean);
  return removed;
}

bool SDStorage::removeWorkDirIfMovedInto(const char* name, bool isDir, void* capture) {
  RecoveryCapture* c = static_cast<RecoveryCapture*>(capture);
  SDStorage* s = c->storage;
  StorageProvider& sp = s->_storageProvider;
  const char* workDir = s->_fileHelper.getWorkDir();
  bool more = true;
  if (isDir) {
    char lostPath[FileHelper::MAX_FILENAME_LENGTH];
    int n = snprintf_P(lostPath, sizeof(lostPath), PATH_FORMAT, s->_fileHelper.getLostDir(), name);
    sdstorage::ChainSharing sharing = n > 0 && n < static_cast<int>(sizeof(lostPath))
        ? sp._getChainSharing(workDir, lostPath, c->testState) : sdstorage::ChainSharing::UNKNOWN;
    if (sharing == sdstorage::ChainSharing::SHARED) {
      c->clean = sp._removeEntryOnly(workDir, c->testState) && s->createWorkingDirs(c->testState);
      if (c->clean) {
        // The move started on an earlier boot, which never got to report it
        s->noteRecovery(RecoveryResult::MOVED_WORK_DIR);
      }
      more = false;
    } else if (sharing == sdstorage::ChainSharing::UNKNOWN) {
      c->clean = false;
      more = false;
    }
  }
  return more;
}

bool SDStorage::moveWorkDirToLost(void* testState) {
  const char* lostDir = _fileHelper.getLostDir();
  uint16_t unused = getLowestUnusedLostNumber(testState);
  char lostPath[FileHelper::MAX_FILENAME_LENGTH];
  bool moved = unused <= MAX_LOST_DIRS && toLostPath(unused, lostPath)
      && (_storageProvider._exists(lostDir, testState) || _storageProvider._mkdir(lostDir, testState))
      && _storageProvider._rename(_fileHelper.getWorkDir(), lostPath, testState)
      && _storageProvider._mkdir(_fileHelper.getWorkDir(), testState);
  if (moved) {
    noteRecovery(RecoveryResult::MOVED_WORK_DIR);
  }
#if defined(DEBUG)
  if (moved) {
    SDStorageHal::print(F("SDStorage::fsck() - work dir moved to "));
    SDStorageHal::println(lostPath);
  } else {
    SDStorageHal::println(F("SDStorage::fsck() - couldn't move the work dir into ~LOST"));
  }
#endif
  return moved;
}

uint16_t SDStorage::getLowestUnusedLostNumber(void* testState) {
  uint16_t number = 1;
  char lostPath[FileHelper::MAX_FILENAME_LENGTH];
  while (number <= MAX_LOST_DIRS && toLostPath(number, lostPath)
         && _storageProvider._exists(lostPath, testState)) {
    number++;
  }
  return number;
}

bool SDStorage::toLostPath(uint16_t number, char* buffer) {
  int n = snprintf_P(buffer, FileHelper::MAX_FILENAME_LENGTH, LOST_PATH_FORMAT,
                     _fileHelper.getLostDir(), number);
  return n > 0 && n < static_cast<int>(FileHelper::MAX_FILENAME_LENGTH);
}

bool SDStorage::toWorkPath(const char* name, char* buffer) {
  int n = snprintf_P(buffer, FileHelper::MAX_FILENAME_LENGTH, PATH_FORMAT, _fileHelper.getWorkDir(), name);
  return n > 0 && n < static_cast<int>(FileHelper::MAX_FILENAME_LENGTH);
}

void SDStorage::noteRecovery(RecoveryResult result) {
  if (result > _recoveryResult) {
    _recoveryResult = result;
  }
}

bool SDStorage::removeUnlessLost(const char* name, bool isDir, void* capture) {
  RecoveryCapture* c = static_cast<RecoveryCapture*>(capture);
  SDStorage* s = c->storage;
  char path[FileHelper::MAX_FILENAME_LENGTH];
  int n = snprintf_P(path, sizeof(path), PATH_FORMAT, s->_fileHelper.getRootDir(), name);
  bool removed = n > 0 && n < static_cast<int>(sizeof(path));
  if (removed && strcmp(path, s->_fileHelper.getLostDir()) != 0) {
    removed = isDir ? s->_storageProvider._removeTree(path, c->testState)
                    : s->_storageProvider._remove(path, c->testState);
  }
  c->clean = removed;
  return removed;
}
