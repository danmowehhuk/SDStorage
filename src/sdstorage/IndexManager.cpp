#include "IndexManager.h"
#include "../hal/SDStorageHal.h"

using namespace SDStorageStrings;

bool IndexManager::idxUpsert(Index idx, IndexEntry* entry, Transaction* txn) {
  return idxUpsert(nullptr, idx, entry, txn);
}

bool IndexManager::idxUpsert(void* testState, Index idx, IndexEntry* entry, Transaction* txn) {
  if (!idx.name || isEmpty(entry->key)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxUpsert - index name and entry key cannot be empty"));
#endif
    return false;
  }
  IndexTransaction iTxn = _makeIndexTransaction(testState, idx, txn);
  if (!iTxn.idxFilename || !iTxn.txn) return false;

  IndexScanFilters::IdxScanCapture state(entry->key, entry->value);
  size_t bufSize = _storageProvider->getBufferSize();
  char newLine[bufSize];
  if (!IndexHelpers::toIndexLine(entry, newLine, bufSize)) {
    // Problem with IndexEntry conversion - leave state.didUpsert as false
    return false;
  }
  bool success = false;
  if (isEmpty(iTxn.tmpFilename)) {
    // Problem with transaction that was passed in - leave state.didUpsert as false
  } else if (!_storageProvider->_exists(iTxn.readSource, testState)) {
    // First write to the index - nothing to preserve, write straight to tmpFilename
    success = _storageProvider->_writeNewIndex(iTxn.tmpFilename, newLine, testState);
    state.didUpsert = true;
  } else {
    char scratchFilename[FileHelper::MAX_FILENAME_LENGTH];
    if (_getScratchFilename(iTxn.tmpFilename, scratchFilename, FileHelper::MAX_FILENAME_LENGTH)) {
      // A new key that sorts after every other goes at the end
      success = _storageProvider->_updateIndex(iTxn.readSource, scratchFilename, IndexScanFilters::idxUpsertFilter,
                                               &state, newLine, &state.didUpsert, testState);
      if (success) {
        state.didUpsert = true;
        success = _swapIntoPlace(scratchFilename, iTxn.tmpFilename, testState);
      }
    }
  }
  iTxn.success = (success & state.didUpsert);
  return _txnManager->finalizeTxn(iTxn.txn, iTxn.isImplicitTxn, iTxn.success, testState);
}

bool IndexManager::idxClear(void* testState, Index idx, Transaction* txn) {
  if (!idx.name) {
    return false;
  }
  IndexTransaction iTxn = _makeIndexTransaction(testState, idx, txn);
  if (!iTxn.idxFilename || !iTxn.txn) {
    return false;
  }
  // What the index holds may be damaged, so it isn't read
  iTxn.success = !isEmpty(iTxn.tmpFilename)
      && _storageProvider->_writeNewIndex(iTxn.tmpFilename, nullptr, testState);
  return _txnManager->finalizeTxn(iTxn.txn, iTxn.isImplicitTxn, iTxn.success, testState);
}

bool IndexManager::idxRemove(Index idx, const char* key, Transaction* txn) {
  return idxRemove(nullptr, idx, key, txn);
}

bool IndexManager::idxRemove(void* testState, Index idx, const char* key, Transaction* txn) {
    if (!idx.name || isEmpty(key)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxRemove - index name and key cannot be empty"));
#endif
    return false;
  }
  IndexTransaction iTxn = _makeIndexTransaction(testState, idx, txn);
  if (!iTxn.idxFilename || !iTxn.txn) return false;

  IndexScanFilters::IdxScanCapture state(key);
  bool success = false;
  if (!isEmpty(iTxn.tmpFilename) && _storageProvider->_exists(iTxn.readSource, testState)) {
    char scratchFilename[FileHelper::MAX_FILENAME_LENGTH];
    if (_getScratchFilename(iTxn.tmpFilename, scratchFilename, FileHelper::MAX_FILENAME_LENGTH)) {
      success = _storageProvider->_updateIndex(iTxn.readSource, scratchFilename, IndexScanFilters::idxRemoveFilter,
                                               &state, nullptr, nullptr, testState);
      if (success) success = _swapIntoPlace(scratchFilename, iTxn.tmpFilename, testState);
    }
  }
  iTxn.success = (success & state.didRemove);
  return _txnManager->finalizeTxn(iTxn.txn, iTxn.isImplicitTxn, iTxn.success, testState);
}

bool IndexManager::idxRename(Index idx, const char* oldKey, const char* newKey, Transaction* txn) {
  return idxRename(nullptr, idx, oldKey, newKey, txn);
}

bool IndexManager::idxRename(void* testState, Index idx, const char* oldKey, const char* newKey, Transaction* txn) {
  if (!idx.name || isEmpty(oldKey) || isEmpty(newKey)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxRename - index name, oldKey and newKey cannot be empty"));
#endif
    return false;
  }

  IndexTransaction iTxn = _makeIndexTransaction(testState, idx, txn);
  if (!iTxn.idxFilename || !iTxn.txn) return false;

  bool success = false;
  IndexScanFilters::IdxScanCapture lookupState(oldKey);
  IndexScanFilters::IdxScanCapture state(oldKey, newKey, true);
  success = _idxScan(iTxn.readSource, &lookupState, testState);

  if (!success) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxRename - index scan failed"));
#endif
  } else {
    if (!lookupState.keyExists) {
#if (defined(DEBUG))
      SDStorageHal::print(F("Key to rename '"));
      SDStorageHal::print(oldKey);
      SDStorageHal::print(F("' not in "));
      SDStorageHal::println(iTxn.readSource);
#endif
    }

    if (!isEmpty(iTxn.tmpFilename) && lookupState.keyExists) {
      if (state.value) free(state.value);
      state.value = nullptr;
      state.value = strdup(lookupState.value);
      char scratchFilename[FileHelper::MAX_FILENAME_LENGTH];
      IndexEntry newEntry(newKey, state.value);
      size_t bufSize = _storageProvider->getBufferSize();
      char newLine[bufSize];
      if (_getScratchFilename(iTxn.tmpFilename, scratchFilename, FileHelper::MAX_FILENAME_LENGTH)
          && IndexHelpers::toIndexLine(&newEntry, newLine, bufSize)) {
        // A new key that sorts after every other goes at the end
        success = _storageProvider->_updateIndex(iTxn.readSource, scratchFilename, IndexScanFilters::idxRenameFilter,
                                                 &state, newLine, &state.didInsert, testState);
        if (success) {
          state.didInsert = true;
        }
        // Without the old key, the rewrite holds the new one twice or not at all
        if (success && state.didRemove) {
          success = _swapIntoPlace(scratchFilename, iTxn.tmpFilename, testState);
        }
      } else {
        success = false;
      }
    }
  }
  iTxn.success = (success && state.didRemove && state.didInsert);
  return _txnManager->finalizeTxn(iTxn.txn, iTxn.isImplicitTxn, iTxn.success, testState);
}

bool IndexManager::idxLookup(Index idx, const char* key, char* buffer, size_t bufferSize, void* testState) {
  if (!idx.name || isEmpty(key) || !buffer || bufferSize <= 0) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxLookup - index name, key and buffer required"));
#endif
    return false;
  }
  char idxFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->indexFilename(idx, idxFilename, FileHelper::MAX_FILENAME_LENGTH)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxLookup - indexFilename failure"));
#endif
    return false;
  }
  IndexScanFilters::IdxScanCapture state(key);
  bool success = false;
  success = _idxScan(idxFilename, &state, testState);
  if (success) { // the scan worked, but was the key found?
    if (state.keyExists) {
      static const char fmt[] PROGMEM = "%s";
      int n = snprintf_P(buffer, bufferSize, fmt, state.value);
      if (n < 0 || static_cast<size_t>(n) >= bufferSize) {
        // Truncated or error
        buffer[bufferSize - 1] = '\0';
        success = false;
      }
    } else {
      // key not found
      success = false;
    }
  }
  return success;
}

bool IndexManager::idxHasKey(Index idx, const char* key, void* testState) {
  if (!idx.name || isEmpty(key)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxLookup - index name and key"));
#endif
    return false;
  }
  char idxFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->indexFilename(idx, idxFilename, FileHelper::MAX_FILENAME_LENGTH)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxLookup - indexFilename failure"));
#endif
    return false;
  }
  IndexScanFilters::IdxScanCapture state(key);
  bool success = false;
  success = _idxScan(idxFilename, &state, testState);
  return (success && state.keyExists);
}

bool IndexManager::idxPrefixSearch(Index idx, SearchResults* results, void* testState) {
  if (!idx.name) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxPrefixSearch - index is required"));
#endif
    return false;
  }
  char idxFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->indexFilename(idx, idxFilename, FileHelper::MAX_FILENAME_LENGTH)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::idxLookup - indexFilename failure"));
#endif
    return false;
  }
  if (!_storageProvider->_exists(idxFilename, testState)) {
    // Index has no entries - return empty search results
    return true;
  }
  bool success = _storageProvider->_scanIndexFrom(idxFilename, results->searchPrefix,
      IndexScanFilters::idxPrefixSearchFilter, results, testState);
  if (results->trieMode) {
    // clean up the partial matchResult
    if (results->matchResult) {
      KeyValue* toDelete = results->matchResult;
      results->matchResult = nullptr;
      delete toDelete;
    }
  } else { 
    // Not using trie mode, so clean up the partial trie result
    if (results->trieResult) {
      KeyValue* toDelete = results->trieResult;
      results->trieResult = nullptr;
      delete toDelete;
    }
  }
  return success;
};

/*
 * Scans the index looking for state->key and populating the state->keyExists and state->value
 * fields on the IdxScanCapture object passed in. Scanning starts where a binary search puts it,
 * and stops at the key or once past where it would be.
 */
bool IndexManager::_idxScan(const char* idxFilename, IndexScanFilters::IdxScanCapture* state, void* testState) {
  if (!idxFilename || !state || isEmpty(state->key)) {
#if (defined(DEBUG))
    SDStorageHal::println(F("IndexManager::_idxScan - index name and key cannot be empty"));
#endif
    return false;
  }
  bool success = false;
  if (_storageProvider->_exists(idxFilename, testState)) {
    success = _storageProvider->_scanIndexFrom(idxFilename, state->key,
        IndexScanFilters::idxLookupFilter, state, testState);
  }
  return success;
}

IndexManager::IndexTransaction IndexManager::_makeIndexTransaction(void* testState, Index idx, Transaction* txn) {
  IndexManager::IndexTransaction idxTxn;
  idxTxn.txn = txn;
  idxTxn.idx = &idx;
  char idxFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (_fileHelper->indexFilename(idx, idxFilename, FileHelper::MAX_FILENAME_LENGTH)) {
    idxTxn.idxFilename = strdup(idxFilename);
  }
  if (txn == nullptr) {
    idxTxn.isImplicitTxn = true;
    idxTxn.txn = _txnManager->beginTxn(testState, idxTxn.idxFilename);
  } else {
    idxTxn.txn = txn;
  }
  idxTxn.tmpFilename = _txnManager->getTmpFilename(idxTxn.txn, idxTxn.idxFilename);
  idxTxn.readSource = _txnManager->getReadSource(idxTxn.txn, idxTxn.idxFilename, testState);
  return idxTxn;
}

bool IndexManager::_getScratchFilename(const char* tmpFilename, char* buffer, size_t bufferSize) {
  size_t len = strlen(tmpFilename);
  // tmpFilename always ends in ".tmp" (see Transaction::add / _SDSTORAGE_TXN_TMP_EXTSN)
  if (len < 4 || len + 1 > bufferSize) return false;
  memcpy(buffer, tmpFilename, len + 1); // include the null terminator
  buffer[len - 3] = 't';
  buffer[len - 2] = 'm';
  buffer[len - 1] = '2';
  return true;
}

bool IndexManager::_swapIntoPlace(const char* scratchFilename, const char* tmpFilename, void* testState) {
  if (_storageProvider->_exists(tmpFilename, testState)) {
    if (!_storageProvider->_remove(tmpFilename, testState)) return false;
  }
  return _storageProvider->_rename(scratchFilename, tmpFilename, testState);
}

