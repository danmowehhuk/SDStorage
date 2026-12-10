#include "SimpleSDStorage.h"
#include <string.h>

bool SimpleSDStorage::read(const char* filename, char* buffer, size_t bufferSize, void* testState) {
  return read(FileHelper::Filename(filename), buffer, bufferSize, testState);
}

bool SimpleSDStorage::read(const FlashStr* filename, char* buffer, size_t bufferSize, void* testState) {
  return read(FileHelper::Filename(filename), buffer, bufferSize, testState);
}

bool SimpleSDStorage::write(const char* filename, const char* text, void* testState) {
  return write(FileHelper::Filename(filename), text, testState);
}

bool SimpleSDStorage::write(const FlashStr* filename, const char* text, void* testState) {
  return write(FileHelper::Filename(filename), text, testState);
}

bool SimpleSDStorage::read(FileHelper::Filename filename, char* buffer, size_t bufferSize, void* testState) {
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  bool valid = buffer && bufferSize > 0;
  bool loaded = valid
    && _fileHelper->canonicalFilename(filename, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH)
    && _storageProvider->_readText(resolvedFilename, buffer, bufferSize, testState);
  if (valid && !loaded) {
    buffer[0] = '\0';
  }
  return loaded;
}

bool SimpleSDStorage::write(FileHelper::Filename filename, const char* text, void* testState) {
  char resolvedFilename[FileHelper::MAX_FILENAME_LENGTH];
  bool written = false;
  Transaction* txn = nullptr;
  if (text
      && _fileHelper->canonicalFilename(filename, resolvedFilename, FileHelper::MAX_FILENAME_LENGTH)
      && makeParentDirs(resolvedFilename, testState)) {
    txn = _txnManager->beginTxn(testState, resolvedFilename);
  }
  if (txn) {
    char* tmpFilename = _txnManager->getTmpFilename(txn, resolvedFilename);
    bool staged = tmpFilename && _storageProvider->_writeText(tmpFilename, text, testState);
    written = _txnManager->finalizeTxn(txn, true, staged, testState);
  }
  return written;
}

bool SimpleSDStorage::makeParentDirs(char* resolvedFilename, void* testState) {
  bool made = true;
  // canonicalFilename() puts a '/' right after the root directory.
  char* slash = resolvedFilename + strlen(_fileHelper->getRootDir());
  while (made && (slash = strchr(slash + 1, '/')) != nullptr) {
    *slash = '\0';
    const char* dirName = strrchr(resolvedFilename, '/') + 1;
    made = FileHelper::isValidFAT16Filename(dirName)
      && (_storageProvider->_exists(resolvedFilename, testState)
          || _storageProvider->_mkdir(resolvedFilename, testState));
    *slash = '/';
  }
  return made;
}
