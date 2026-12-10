#include "SequenceManager.h"
#include <stdint.h>

using namespace SDStorageStrings;

// PROGMEM key for the single field persisted in a sequence file
static const char _SDSTORAGE_SEQ_VALUE_KEY[] PROGMEM = "v";

// Minimal internal DTO wrapping a sequence's persisted uint64_t value.
// Never exposed outside this file - SDStorage users only ever see the
// uint64_t (or converted string) that comes out of current()/next().
class SequenceValue: public StreamableDTO {
  public:
    uint64_t value = 0;

    void setValue(uint64_t v) {
      value = v;
      char strBuffer[21]; // max uint64_t digits (20) + null terminator
      if (uint64ToString(value, strBuffer, sizeof(strBuffer))) {
        put_P(_SDSTORAGE_SEQ_VALUE_KEY, strBuffer);
      }
    }

  protected:
    void parseValue(uint16_t lineNumber, const char* key, const char* val) override {
      if (strcmp_P(key, _SDSTORAGE_SEQ_VALUE_KEY) == 0) {
        value = stringToUint64(val);
      } else {
        StreamableDTO::parseValue(lineNumber, key, val);
      }
    }
};

uint64_t SequenceManager::loadStoredValue(const char* seqFilename, void* testState, bool* fileExists, bool* anomalous) {
  FileStatus found = _storageProvider->_findFile(seqFilename, testState);
  *fileExists = found == FileStatus::OK;
  // A card error says nothing about whether the sequence was ever written,
  // so it never reads as a new one
  *anomalous = found == FileStatus::UNREADABLE;
  uint64_t value = 0;
  if (*fileExists) {
    SequenceValue val;
    *anomalous = _storageProvider->_loadFromStream(seqFilename, &val, testState) != FileStatus::OK
        || val.value == 0;
    value = *anomalous ? 0 : val.value;
  }
  return value;
}

FileStatus SequenceManager::check(Sequence seq, void* testState) {
  char seqFilename[FileHelper::MAX_FILENAME_LENGTH];
  FileStatus status = FileStatus::UNREADABLE;
  if (seq.name && _fileHelper->sequenceFilename(seq, seqFilename, FileHelper::MAX_FILENAME_LENGTH)) {
    status = _storageProvider->_findFile(seqFilename, testState);
  }
  if (status == FileStatus::OK) {
    SequenceValue val;
    FileStatus loaded = _storageProvider->_loadFromStream(seqFilename, &val, testState);
    status = loaded == FileStatus::UNREADABLE ? FileStatus::UNREADABLE
        : loaded == FileStatus::OK && val.value != 0 ? FileStatus::OK : FileStatus::DAMAGED;
  }
  return status;
}

uint64_t SequenceManager::current(Sequence seq, void* testState) {
  if (!seq.name) return 0;
  char seqFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->sequenceFilename(seq, seqFilename, FileHelper::MAX_FILENAME_LENGTH)) return 0;

  bool fileExists = false, anomalous = false;
  uint64_t value = loadStoredValue(seqFilename, testState, &fileExists, &anomalous);
  if (!fileExists && !anomalous) {
    // Reading a sequence before seqNext()/init() has ever written it is a
    // usage error, not a legitimate "starts at 0" state - only next()'s own
    // bootstrap path (below) is allowed to treat a missing file as 0.
    if (_errFunction != nullptr) _errFunction();
  }
  // A damaged file fails without errFunction: the app can check and rebuild it
  return anomalous ? 0 : value;
}

uint64_t SequenceManager::followingValue(const char* readSource, void* testState) {
  // Unlike the public current(), this legitimately treats "file doesn't
  // exist yet" as the start of a brand-new sequence (0, about to become
  // 1) - only an existing-but-unreadable/corrupt file is an error here.
  bool fileExists = false, anomalous = false;
  uint64_t curr = loadStoredValue(readSource, testState, &fileExists, &anomalous);
  uint64_t following = 0;
  if (anomalous) {
    // Fails without errFunction: the app can check and rebuild it
  } else if (curr == UINT64_MAX) {
    // Incrementing would wrap to 0, risking a collision with the sequence's
    // initial value. Let the caller's errFunction decide how to handle this
    // rather than hanging or silently wrapping.
    if (_errFunction != nullptr) _errFunction();
  } else {
    following = curr + 1;
  }
  return following;
}

uint64_t SequenceManager::peekNext(Sequence seq, void* testState) {
  if (!seq.name) return 0;
  char seqFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->sequenceFilename(seq, seqFilename, FileHelper::MAX_FILENAME_LENGTH)) return 0;
  return followingValue(seqFilename, testState);
}

uint64_t SequenceManager::next(void* testState, Sequence seq, Transaction* txn) {
  if (!seq.name) return 0;

  char seqFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->sequenceFilename(seq, seqFilename, FileHelper::MAX_FILENAME_LENGTH)) return 0;

  // If a prior next()/init() call already ran on this same still-open
  // explicit transaction, its result is sitting unread in the txn's tmp
  // file - the committed file hasn't changed yet. getReadSource() returns
  // that staged tmp file instead of the committed one whenever it already
  // exists, so a second next() call on the same txn reads its own prior
  // result instead of silently returning the same value twice.
  const char* readSource = seqFilename;
  if (txn != nullptr) {
    char* staged = _txnManager->getReadSource(txn, seqFilename, testState);
    if (staged) readSource = staged;
  }
  // This also covers the staged-tmp-file case above: getReadSource() only
  // ever returns that path once it exists, so followingValue() finding it
  // unreadable or holding 0 (next()/init() never persist 0) is correctly
  // treated as the same anomaly as a corrupt committed file, not as "start
  // a new sequence".
  uint64_t nextVal = followingValue(readSource, testState);
  if (nextVal == 0) return 0;

  bool isImplicitTxn = (txn == nullptr);
  if (isImplicitTxn) {
    txn = _txnManager->beginTxn(testState, seqFilename);
  }
  if (!txn) return 0;

  char* tmpFilename = _txnManager->getTmpFilename(txn, seqFilename);
  bool success = false;
  if (!isEmpty(tmpFilename)) {
    SequenceValue val;
    val.setValue(nextVal);
    success = _storageProvider->_writeToStream(tmpFilename, &val, testState);
  }
  bool committed = _txnManager->finalizeTxn(txn, isImplicitTxn, success, testState);
  return (success && committed) ? nextVal : 0;
}

bool SequenceManager::init(void* testState, Sequence seq, uint64_t initialValue, Transaction* txn) {
  if (!seq.name) return false;
  if (initialValue == 0) {
    // 0 is reserved throughout this API to mean "never initialized" (and is
    // never a value next()/init() legitimately persist) - an explicit
    // initial value of 0 would be indistinguishable from that state, and
    // from a corrupted read, on every later current()/next() call.
    if (_errFunction != nullptr) _errFunction();
    return false;
  }
  char seqFilename[FileHelper::MAX_FILENAME_LENGTH];
  if (!_fileHelper->sequenceFilename(seq, seqFilename, FileHelper::MAX_FILENAME_LENGTH)) return false;

  bool isImplicitTxn = (txn == nullptr);
  if (isImplicitTxn) {
    txn = _txnManager->beginTxn(testState, seqFilename);
  }
  if (!txn) return false;

  char* tmpFilename = _txnManager->getTmpFilename(txn, seqFilename);
  bool success = false;
  if (!isEmpty(tmpFilename)) {
    SequenceValue val;
    val.setValue(initialValue);
    success = _storageProvider->_writeToStream(tmpFilename, &val, testState);
  }
  bool committed = _txnManager->finalizeTxn(txn, isImplicitTxn, success, testState);
  return success && committed;
}

bool SequenceManager::current(Sequence seq, char* out, SeqToString f, void* testState) {
  if (!out || !f) return false;
  uint64_t val = current(seq, testState);
  if (val == 0) return false;
  return f(val, out);
}

bool SequenceManager::peekNext(Sequence seq, char* out, SeqToString f, void* testState) {
  if (!out || !f) return false;
  uint64_t val = peekNext(seq, testState);
  if (val == 0) return false;
  return f(val, out);
}

bool SequenceManager::next(void* testState, Sequence seq, char* out, SeqToString f, Transaction* txn) {
  if (!out || !f) return false;
  uint64_t val = next(testState, seq, txn);
  if (val == 0) return false;
  return f(val, out);
}
