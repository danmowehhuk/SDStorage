#include "TransactionManager.h"
#include "../hal/SDStorageHal.h"

bool TransactionManager::commitTxn(Transaction* txn, void* testState) {
  bool applied = false;
  do {
    char oldName[FileHelper::MAX_FILENAME_LENGTH];
    if (!txn->getFilename(oldName, FileHelper::MAX_FILENAME_LENGTH)) break;
    txn->setCommitted();
    char newName[FileHelper::MAX_FILENAME_LENGTH];
    if (!txn->getFilename(newName, FileHelper::MAX_FILENAME_LENGTH)) break;
    if (!_storageProvider->_rename(oldName, newName, testState)) break;
    applied = applyChanges(txn, false, testState);
  } while (false);

  if (applied) {
    cleanupTxn(txn, testState);
  } else {
    /*
     * Leave the card as it is, commit file included: fsck() on the next
     * begin() finishes a commit that started, or rolls back one that didn't.
     */
#if defined(DEBUG)
    SDStorageHal::println(F("ERROR: TransactionManager::commitTxn - left for fsck"));
#endif
    // The commit file may yet be applied over a later save of the same files
    _commitUnfinished = true;
    if (_errFunction != nullptr) _errFunction();
    delete txn;
  }
  return applied;
}

bool TransactionManager::abortTxn(Transaction* txn, void* testState) {

  auto cleanupFunction = [](const char* /*filename*/, const char* tmpFilename, bool /*keyPmem*/,
                            bool /*valPmem*/, void* capture) -> bool {
    TransactionCapture* c = static_cast<TransactionCapture*>(capture);
    if (strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) == 0) {
      // Tombstone - nothing to clean up
    } else if (c->storageProvider->_exists(tmpFilename, c->ts)) {
      if (!c->storageProvider->_remove(tmpFilename, c->ts)) {
#if defined(DEBUG)
        SDStorageHal::print(tmpFilename);
        SDStorageHal::println(F(" could not be removed"));
#endif
        c->success = false;
        return false;
      }
    }
    return true;
  };

  TransactionCapture capture(_storageProvider, testState);
  txn->processEntries(cleanupFunction, &capture);
  if (!capture.success) {
    /*
     * At least one tmp file was not cleaned up. This should not cause
     * problems. They should be cleaned up by fsck() on the next startup.
     */
#if defined(DEBUG)
    SDStorageHal::println(F("TransactionManager abortTxn failed"));
#endif
  }
  cleanupTxn(txn, testState);
  return capture.success;
}

/*
 * Locks a file to the transaction, creating a temp file for writing
 */
bool TransactionManager::addFileToTxn(Transaction* txn, void* testState, const char* filename, bool isPmem) {
  FileHelper::Filename fname(filename, isPmem);
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->canonicalFilename(fname, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH)) {
#if defined(DEBUG)
        SDStorageHal::print(F("canonicalFilename failed for "));
        SDStorageHal::println(fname.name);
#endif
    return false;
  }
  bool result = false;
  if (!_storageProvider->_exists(resolvedFilename, testState)) {
    do {
      // FAT16 validation already happened inside canonicalFilename() above,
      // before any transaction/lock state existed - no need to repeat it here.
      char path[FileHelper::MAX_FILENAME_LENGTH];
      if (!FileHelper::getPathFromFilename(resolvedFilename, path, FileHelper::MAX_FILENAME_LENGTH)) break;
      if (!_storageProvider->_exists(path, testState)) {
#if defined(DEBUG)
        SDStorageHal::print(F("Directory does not exist: "));
        SDStorageHal::println(path);
#endif
        break;
      }
      if (!_storageProvider->_isDir(path, testState)) {
#if defined(DEBUG)
        SDStorageHal::print(F("Not a directory: "));
        SDStorageHal::println(path);
#endif
        break;
      }
      result = true;
    } while (false);
  } else if (_storageProvider->_isDir(resolvedFilename, testState)) {
    // Committing would replace the directory, or lose it with what it holds
#if defined(DEBUG)
    SDStorageHal::print(F("Not a file: "));
    SDStorageHal::println(resolvedFilename);
#endif
  } else {
    result = true;
  }

  if (result) {

    txn->add(resolvedFilename);
    char* tmpFilename = txn->getTmpFilename(resolvedFilename);
    if (tmpFilename && _storageProvider->_exists(tmpFilename, testState)) {
  #if defined(DEBUG)
      SDStorageHal::print(F("Transaction file already exists: "));
      SDStorageHal::println(tmpFilename);
  #endif
      result = false;
    }
  }
  return result;
}

char* TransactionManager::getTmpFilename(Transaction* txn, const char* filename, bool isPmem) {
  char* tmpFilename = txn->getTmpFilename(filename, isPmem);
  if (!tmpFilename) {
#if defined(DEBUG)
    if (isPmem) {
      SDStorageHal::print(reinterpret_cast<const FlashStr*>(filename));
    } else {
      SDStorageHal::print(filename);
    }
    SDStorageHal::println(F(" not part of this transaction"));
#endif
    return nullptr;
  } else if (strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) == 0) {
#if defined(DEBUG)
    if (isPmem) {
      SDStorageHal::print(reinterpret_cast<const FlashStr*>(filename));
    } else {
      SDStorageHal::print(filename);
    }
    SDStorageHal::println(F(" is marked for delete"));
#endif
    return nullptr;
  }
  return tmpFilename;
}

char* TransactionManager::getReadSource(Transaction* txn, const char* filename, void* testState, bool isPmem) {
  char* tmpFilename = txn->getTmpFilename(filename, isPmem);
  if (!tmpFilename || strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) == 0) {
    return nullptr;
  }
  if (_storageProvider->_exists(tmpFilename, testState)) {
    // An earlier edit in this transaction already staged content here -
    // that's now the source of truth, not the original file.
    return tmpFilename;
  }
  return const_cast<char*>(filename);
}

bool TransactionManager::isErased(Transaction* txn, const char* filename, bool isPmem) {
  char* tmpFilename = txn->getTmpFilename(filename, isPmem);
  return tmpFilename && strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) == 0;
}

bool TransactionManager::finalizeTxn(Transaction* txn, bool autoCommit, bool success, void* testState) {
  if (autoCommit) {
    if (success) {
      return commitTxn(txn, testState);
    } else {
      abortTxn(txn, testState);
      return false;
    }
  } else if (success) {
    return true;
  } else {
    return false;
  }
}

void TransactionManager::cleanupTxn(Transaction* txn, void* testState) {
  char txnFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!txn->getFilename(txnFilename, FileHelper::MAX_FILENAME_LENGTH)) {
#if defined(DEBUG)
    SDStorageHal::println(F("cleanupTxn failed"));
#endif
  }
  if (!_storageProvider->_remove(txnFilename, testState)) {
#if defined(DEBUG)
    SDStorageHal::print(F("Could not remove "));
    SDStorageHal::println(txnFilename);
#endif
  }
  delete txn;
}

bool TransactionManager::applyChange(StorageProvider* storageProvider, const char* filename,
                                     const char* tmpFilename, void* testState) {
  bool applied = false;
  if (strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) == 0) {
    applied = !storageProvider->_exists(filename, testState)
        || storageProvider->_remove(filename, testState);
  } else if (!storageProvider->_exists(tmpFilename, testState)) {
    // Applied already, or never written
    applied = true;
  } else if (!storageProvider->_exists(filename, testState)) {
    applied = storageProvider->_rename(tmpFilename, filename, testState);
  } else {
    sdstorage::ChainSharing sharing = storageProvider->_getChainSharing(tmpFilename, filename, testState);
    if (sharing == sdstorage::ChainSharing::SHARED) {
      // A rename cut short: filename already holds the new data, and removing
      // it would free that data
      applied = storageProvider->_removeEntryOnly(tmpFilename, testState);
    } else if (sharing == sdstorage::ChainSharing::SEPARATE) {
      applied = storageProvider->_remove(filename, testState)
          && storageProvider->_rename(tmpFilename, filename, testState);
    }
    // UNKNOWN: removing either might free the other's data, so neither goes
  }
  return applied;
}

bool TransactionManager::makeMissing(StorageProvider* storageProvider, const char* filename,
                                     const char* tmpFilename, void* testState) {
  bool missing = !storageProvider->_exists(filename, testState);
  if (!missing) {
    bool separate = strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) == 0
        || !storageProvider->_exists(tmpFilename, testState)
        || storageProvider->_getChainSharing(tmpFilename, filename, testState) == sdstorage::ChainSharing::SEPARATE;
    missing = separate && (storageProvider->_remove(filename, testState)
                           || storageProvider->_removeEntryOnly(filename, testState));
  }
  return missing;
}

bool TransactionManager::applyChanges(Transaction* txn, bool loseUnappliable, void* testState) {

  auto applyChangesFunction = [](const char* filename, const char* tmpFilename, bool /*keyPmem*/,
                                 bool /*valuePmem*/, void* capture) -> bool {
    TransactionCapture* c = static_cast<TransactionCapture*>(capture);
    StorageProvider* sp = c->storageProvider;
    bool applied = false;
    for (uint8_t attempt = 0; !applied && attempt < APPLY_ATTEMPTS; attempt++) {
      if (attempt > 0) {
        SDStorageHal::delay(APPLY_RETRY_DELAY_MS);
      }
      applied = applyChange(sp, filename, tmpFilename, c->ts);
    }
    if (!applied && c->loseUnappliable) {
      applied = makeMissing(sp, filename, tmpFilename, c->ts);
      // A delete that leaves the file missing did what it was asked
      bool lost = applied && strcmp_P(tmpFilename, _SDSTORAGE_TOMBSTONE) != 0;
      c->lostFiles = c->lostFiles || lost;
#if defined(DEBUG)
      if (lost) {
        SDStorageHal::print(F("Change couldn't be applied, file lost: "));
        SDStorageHal::println(filename);
      }
#endif
    }
    if (!applied) {
#if defined(DEBUG)
      SDStorageHal::print(F("Change couldn't be applied: "));
      SDStorageHal::println(filename);
#endif
      c->success = false;
    }
    // Losing what can't be applied, every other change still gets its chance
    return applied || c->loseUnappliable;
  };

  TransactionCapture capture(_storageProvider, testState);
  capture.loseUnappliable = loseUnappliable;
  txn->processEntries(applyChangesFunction, &capture);
  _lostFiles = capture.lostFiles;
  return capture.success;
}
