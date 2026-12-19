#include "StorageProvider.h"
#include "FileChecksum.h"
#include "IndexScanFilters.h"
#include "Strings.h"

#if !defined(__SDSTORAGE_TEST)
#include <string.h>

namespace {

  // Longest path _removeTree() handles, with its terminator. SDStorage's
  // root is one level deep and its names are 8.3.
  const size_t TREE_PATH_SIZE = 80;

#if defined(NO_ARDUINO)
  // Removes everything in the directory at path, then the directory.
  // path's buffer holds TREE_PATH_SIZE; names are appended to it in turn.
  bool removeTree(char* path) {
    FATFS_DIR dir;
    if (f_opendir(&dir, path) != FR_OK) return false;
    size_t length = strlen(path);
    FILINFO info;
    bool ok = true;
    // Rewinds before each read, so removals never disturb the next read.
    while (ok && f_readdir(&dir, nullptr) == FR_OK && f_readdir(&dir, &info) == FR_OK
           && info.fname[0]) {
      if (length + 1 + strlen(info.fname) >= TREE_PATH_SIZE) {
        ok = false;
        break;
      }
      path[length] = '/';
      strcpy(path + length + 1, info.fname);
      ok = (info.fattrib & AM_DIR) ? removeTree(path) : f_unlink(path) == FR_OK;
      path[length] = '\0';
    }
    f_closedir(&dir);
    return ok && f_unlink(path) == FR_OK;
  }
#else
  // As above, for SdFat. Its File (FsFile on most boards) has no rmRfStar().
  bool removeTree(SdFat& sd, char* path) {
    File dir = sd.open(path, O_RDONLY);
    if (!dir || !dir.isDir()) return false;
    size_t length = strlen(path);
    File entry;
    bool ok = true;
    while (ok && entry.openNext(&dir, O_RDONLY)) {
      char name[TREE_PATH_SIZE];
      size_t nameLength = entry.getName(name, sizeof(name));
      bool isDir = entry.isDir();
      entry.close();
      if (nameLength == 0 || length + 1 + nameLength >= TREE_PATH_SIZE) {
        ok = false;
        break;
      }
      path[length] = '/';
      strcpy(path + length + 1, name);
      ok = isDir ? removeTree(sd, path) : sd.remove(path);
      path[length] = '\0';
    }
    dir.close();
    return ok && sd.rmdir(path);
  }
#endif

}
#endif

/******
 *
 * The following wrapper methods allow sending a state object to a
 * mock version of SdFat when testing on a simulator. These all expect
 * the absolute filename as returned by realFilename(...)
 *
 ******/

bool StorageProvider::_exists(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  return _sd.exists(filename, testState);
#elif defined(NO_ARDUINO)
  FILINFO info;
  return f_stat(filename, &info) == FR_OK;
#else
  return _sd.exists(filename);
#endif
}

sdstorage::FileStatus StorageProvider::_findFile(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  return _sd.findFile(filename, testState);
#elif defined(NO_ARDUINO)
  FILINFO info;
  FRESULT result = f_stat(filename, &info);
  return result == FR_OK ? sdstorage::FileStatus::OK
      : result == FR_NO_FILE || result == FR_NO_PATH ? sdstorage::FileStatus::MISSING
      : sdstorage::FileStatus::UNREADABLE;
#else
  return _sd.exists(filename) ? sdstorage::FileStatus::OK : sdstorage::FileStatus::MISSING;
#endif
}

bool StorageProvider::_mkdir(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  return _sd.mkdir(filename, testState);
#elif defined(NO_ARDUINO)
  return f_mkdir(filename) == FR_OK;
#else
  return _sd.mkdir(filename);
#endif
}

bool StorageProvider::_writeTxnToStream(const char* filename, Transaction* txn, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* dest = nullptr;
#if defined(__SDSTORAGE_TEST)
  dest = _sd.writeTxnFileStream(filename, testState);
  if (!dest) return false;
#elif defined(NO_ARDUINO)
  File file;
  if (!file.open(filename, FA_CREATE_ALWAYS | FA_WRITE)) return false;
  dest = &file;
#else
  // FILE_WRITE appends, so truncate: a rewrite would end with two trailers.
  File file = _sd.open(filename, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  dest = &file;
#endif
  ChecksumWriter writer(dest);
  _streams.send(&writer, txn);
  bool written = writer.finish();
#if (!defined(__SDSTORAGE_TEST))
  bool closed = file.close();
  written = written && closed;
#endif
  return written;
}

bool StorageProvider::_isDir(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
  bool isDir = false;
#if defined(__SDSTORAGE_TEST)
  isDir = _sd.isDirectory(filename, testState);
#elif defined(NO_ARDUINO)
  File file;
  file.open(filename, FA_READ);
  isDir = file.isDirectory();
  file.close();
#else
  File file = _sd.open(filename);
  isDir = file.isDirectory();
  file.close();
#endif
  return isDir;
}

bool StorageProvider::_remove(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  return _sd.remove(filename, testState);
#elif defined(NO_ARDUINO)
  return f_unlink(filename) == FR_OK;
#else
  return _sd.remove(filename);
#endif
}

bool StorageProvider::_removeTree(const char* dirName, void* testState) {
#if defined(__SDSTORAGE_TEST)
  return _sd.removeTree(dirName, testState);
#else
  if (!_exists(dirName, testState)) return true;
  if (strlen(dirName) >= TREE_PATH_SIZE) return false;
  char path[TREE_PATH_SIZE];
  strcpy(path, dirName);
#if defined(NO_ARDUINO)
  return removeTree(path);
#else
  return removeTree(_sd, path);
#endif
#endif
}

bool StorageProvider::_rename(const char* oldFilename, const char* newFilename, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  return _sd.rename(oldFilename, newFilename, testState);
#elif defined(NO_ARDUINO)
  return f_rename(oldFilename, newFilename) == FR_OK;
#else
  return _sd.rename(oldFilename, newFilename);
#endif
}

bool StorageProvider::_listDir(const char* dirName, DirEntryFunction f, void* capture, void* testState) {
  (void)testState;  // used by the test build's mock
  bool listed = false;
#if defined(__SDSTORAGE_TEST)
  listed = _sd.listDir(dirName, f, capture, testState);
#elif defined(NO_ARDUINO)
  FATFS_DIR dir;
  if (f_opendir(&dir, dirName) == FR_OK) {
    FILINFO info;
    bool more = true;
    listed = true;
    while (more && listed) {
      listed = f_readdir(&dir, &info) == FR_OK;
      more = listed && info.fname[0] && f(info.fname, info.fattrib & AM_DIR, capture);
    }
    f_closedir(&dir);
  }
#else
  File dir = _sd.open(dirName, O_RDONLY);
  if (dir && dir.isDir()) {
    File entry;
    bool more = true;
    listed = true;
    while (more && entry.openNext(&dir, O_RDONLY)) {
      char name[13];
      bool named = entry.getName(name, sizeof(name)) > 0;
      bool isDir = entry.isDir();
      entry.close();
      listed = named;
      more = named && f(name, isDir, capture);
    }
    // openNext() stops on a read error as it does at the end
    listed = listed && dir.getError() == 0;
  }
  dir.close();
#endif
  return listed;
}

sdstorage::ChainSharing StorageProvider::_getChainSharing(const char* filename, const char* otherFilename,
                                                         void* testState) {
  (void)testState;  // used by the test build's mock
  sdstorage::ChainSharing sharing = sdstorage::ChainSharing::UNKNOWN;
#if defined(__SDSTORAGE_TEST)
  sharing = _sd.getChainSharing(filename, otherFilename, testState);
#elif defined(NO_ARDUINO)
  DWORD cluster = 0;
  DWORD otherCluster = 0;
  if (f_getclust(filename, &cluster) == FR_OK && f_getclust(otherFilename, &otherCluster) == FR_OK) {
    sharing = cluster != 0 && cluster == otherCluster ? sdstorage::ChainSharing::SHARED
                                                      : sdstorage::ChainSharing::SEPARATE;
  }
#else
  // A cluster's first sector stands in for the cluster: File has no public
  // start cluster.
  File file = _sd.open(filename, O_RDONLY);
  File other = _sd.open(otherFilename, O_RDONLY);
  if (file && other) {
    sharing = file.firstSector() != 0 && file.firstSector() == other.firstSector()
        ? sdstorage::ChainSharing::SHARED : sdstorage::ChainSharing::SEPARATE;
  }
  file.close();
  other.close();
#endif
  return sharing;
}

bool StorageProvider::_removeEntryOnly(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  return _sd.removeEntryOnly(filename, testState);
#elif defined(NO_ARDUINO)
  return f_unlink_entry(filename) == FR_OK;
#else
  (void)filename;
  return false;
#endif
}

bool StorageProvider::_readCardCid(uint8_t* cid, void* testState) {
  (void)testState;  // used by the test build's mock
  // Read into a copy: a failed read can still write into its buffer (the
  // bare-metal driver checks the CRC after reading the bytes), and cid must
  // keep what it held.
  uint8_t copy[CID_SIZE];
  bool filled = false;
#if defined(__SDSTORAGE_TEST)
  filled = _sd.readCID(copy, testState);
#elif defined(NO_ARDUINO)
  filled = disk_ioctl(0, MMC_GET_CID, copy) == RES_OK;
#else
  static_assert(sizeof(cid_t) == CID_SIZE, "SdFat's cid_t isn't the 16-byte CID");
  cid_t sdFatCid;
  filled = _sd.card() && _sd.card()->readCID(&sdFatCid);
  memcpy(copy, &sdFatCid, CID_SIZE);
#endif
  if (filled) {
    memcpy(cid, copy, CID_SIZE);
  }
  return filled;
}

sdstorage::FileStatus StorageProvider::_loadFromStream(const char* filename, StreamableDTO* dto, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* src = nullptr;
#if defined(__SDSTORAGE_TEST)
  src = _sd.loadFileStream(filename, testState);
#elif defined(NO_ARDUINO)
  File file;
  if (file.open(filename, FA_READ) && !file.isDirectory()) {
    src = &file;
  }
#else
  File file = _sd.open(filename, FILE_READ);
  if (file && !file.isDir()) {
    src = &file;
  }
#endif
  sdstorage::FileStatus status = sdstorage::FileStatus::UNREADABLE;
  if (src) {
    ChecksumReader reader(src);
    bool loaded = _streams.load(&reader, dto);
    // Always, so damage reads as DAMAGED even when the DTO also refused it
    bool verified = reader.verify();
    status = _hadReadError(src, testState) ? sdstorage::FileStatus::UNREADABLE
        : !verified ? sdstorage::FileStatus::DAMAGED
        : !loaded ? sdstorage::FileStatus::REJECTED : sdstorage::FileStatus::OK;
  }
#if defined(__SDSTORAGE_TEST)
  delete static_cast<StringStream*>(src);
#else
  file.close();
#endif
  return status;
}

bool StorageProvider::_writeToStream(const char* filename, StreamableDTO* dto, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* dest = nullptr;
#if defined(__SDSTORAGE_TEST)
  dest = _sd.writeFileStream(filename, testState);
  if (!dest) return false;
#elif defined(NO_ARDUINO)
  File file;
  if (!file.open(filename, FA_CREATE_ALWAYS | FA_WRITE)) return false;
  dest = &file;
#else
  // FILE_WRITE appends, so truncate: a rewrite would end with two trailers.
  File file = _sd.open(filename, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  dest = &file;
#endif
  ChecksumWriter writer(dest);
  _streams.send(&writer, dto);
  bool written = writer.finish();
#if (!defined(__SDSTORAGE_TEST))
  bool closed = file.close();
  written = written && closed;
#endif
  return written;
}

bool StorageProvider::_writeNewIndex(const char* indexFilename, const char* line, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* dest = nullptr;
#if defined(__SDSTORAGE_TEST)
  dest = _sd.writeIndexFileStream(indexFilename, testState);
  if (!dest) return false;
#elif defined(NO_ARDUINO)
  File file;
  if (!file.open(indexFilename, FA_CREATE_ALWAYS | FA_WRITE)) return false;
  dest = &file;
#else
  // FILE_WRITE appends, so truncate to replace the contents.
  File file = _sd.open(indexFilename, O_WRONLY | O_CREAT | O_TRUNC);
  if (!file) return false;
  dest = &file;
#endif
  ChecksumWriter writer(dest);
  if (line) {
    StreamableManager::DestinationStream out(&writer);
    out.println(line);
  }
  bool written = writer.finish();
#if (!defined(__SDSTORAGE_TEST))
  bool closed = file.close();
  written = written && closed;
#endif
  return written;
}

bool StorageProvider::_hadReadError(Stream* file, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  (void)file;
  return _sd.readFailed(testState);
#elif defined(NO_ARDUINO)
  return static_cast<File*>(file)->hasReadError();
#else
  return static_cast<File*>(file)->getError() != 0;
#endif
}

sdstorage::FileStatus StorageProvider::_checkFile(const char* filename, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* src = nullptr;
#if defined(__SDSTORAGE_TEST)
  src = _sd.readIndexFileStream(filename, testState);
#elif defined(NO_ARDUINO)
  File file;
  if (file.open(filename, FA_READ) && !file.isDirectory()) {
    src = &file;
  }
#else
  File file = _sd.open(filename, O_RDONLY);
  if (file && !file.isDir()) {
    src = &file;
  }
#endif
  sdstorage::FileStatus status = sdstorage::FileStatus::UNREADABLE;
  if (src) {
    ChecksumReader reader(src);
    bool verified = reader.verify();
    status = _hadReadError(src, testState) ? sdstorage::FileStatus::UNREADABLE
        : verified ? sdstorage::FileStatus::OK : sdstorage::FileStatus::DAMAGED;
  }
#if defined(__SDSTORAGE_TEST)
  delete static_cast<StringStream*>(src);
#else
  file.close();
#endif
  return status;
}

bool StorageProvider::_readText(const char* filename, char* buffer, size_t bufferSize, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* src = nullptr;
#if defined(__SDSTORAGE_TEST)
  src = _sd.readTextFileStream(filename, testState);
#elif defined(NO_ARDUINO)
  File file;
  if (file.open(filename, FA_READ) && !file.isDirectory()) {
    src = &file;
  }
#else
  File file = _sd.open(filename, O_RDONLY);
  if (file && !file.isDir()) {
    src = &file;
  }
#endif
  bool complete = false;
  size_t length = 0;
  if (src) {
    ChecksumReader reader(src);
    bool fits = true;
    int c;
    while (fits && (c = reader.read()) >= 0) {
      if (length + 1 < bufferSize) {
        buffer[length++] = (char)c;
      } else {
        fits = false;
      }
    }
    complete = fits && reader.verify();
  }
  buffer[complete ? length : 0] = '\0';
#if defined(__SDSTORAGE_TEST)
  delete static_cast<StringStream*>(src);
#else
  file.close();
#endif
  return complete;
}

bool StorageProvider::_copyFile(const char* filename, const char* newFilename, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* src = nullptr;
  Stream* dest = nullptr;
#if defined(__SDSTORAGE_TEST)
  src = _sd.readTextFileStream(filename, testState);
  dest = src ? _sd.writeTextFileStream(newFilename, testState) : nullptr;
#elif defined(NO_ARDUINO)
  File file;
  File copy;
  if (file.open(filename, FA_READ) && !file.isDirectory()) {
    src = &file;
  }
  if (src && copy.open(newFilename, FA_CREATE_ALWAYS | FA_WRITE)) {
    dest = &copy;
  }
#else
  File file = _sd.open(filename, O_RDONLY);
  File copy;
  if (file && !file.isDir()) {
    src = &file;
  }
  if (src) {
    copy = _sd.open(newFilename, O_WRONLY | O_CREAT | O_TRUNC);
  }
  if (copy) {
    dest = &copy;
  }
#endif
  bool copied = src && dest;
  // A chunk at a time: FatFs's one sector buffer (FF_FS_TINY) and SdFat's
  // cache swap between the two files each time they alternate
  uint8_t chunk[COPY_CHUNK_SIZE];
  bool more = copied;
  while (more) {
    uint8_t length = 0;
    int c = 0;
    while (length < COPY_CHUNK_SIZE && (c = src->read()) >= 0) {
      chunk[length++] = static_cast<uint8_t>(c);
    }
    for (uint8_t i = 0; copied && i < length; i++) {
      copied = dest->write(chunk[i]) == 1;
    }
    more = copied && c >= 0;
  }
  copied = copied && !_hadReadError(src, testState);
#if defined(__SDSTORAGE_TEST)
  delete static_cast<StringStream*>(src);
#else
  file.close();
  bool closed = copy.close();
  copied = copied && closed;
#endif
  return copied;
}

bool StorageProvider::_writeText(const char* filename, const char* text, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* dest = nullptr;
#if defined(__SDSTORAGE_TEST)
  dest = _sd.writeTextFileStream(filename, testState);
#elif defined(NO_ARDUINO)
  File file;
  if (file.open(filename, FA_CREATE_ALWAYS | FA_WRITE)) {
    dest = &file;
  }
#else
  // FILE_WRITE appends, so truncate to replace the contents.
  File file = _sd.open(filename, O_WRONLY | O_CREAT | O_TRUNC);
  if (file) {
    dest = &file;
  }
#endif
  bool written = false;
  if (dest) {
    ChecksumWriter writer(dest);
    written = true;
    for (const char* p = text; written && *p; p++) {
      written = writer.write((uint8_t)*p) == 1;
    }
    written = written && writer.finish();
  }
#if (!defined(__SDSTORAGE_TEST))
  // A small file's data reaches the card only when it's closed.
  bool closed = file.close();
  written = written && closed;
#endif
  return written;
}

bool StorageProvider::_updateIndex(
      const char* indexFilename, const char* tmpFilename,
      StreamableManager::FilterFunction filter, void* statePtr,
      const char* lineAtEnd, const bool* lineAlreadyPlaced, void* testState) {
  (void)testState;  // used by the test build's mock
  Stream* src = nullptr;
  Stream* dest = nullptr;
#if defined(__SDSTORAGE_TEST)
  src = _sd.readIndexFileStream(indexFilename, testState);
  dest = _sd.writeIndexFileStream(tmpFilename, testState);
#elif defined(NO_ARDUINO)
  File srcFile;
  if (!srcFile.open(indexFilename, FA_READ)) return false;
  File destFile;
  if (!destFile.open(tmpFilename, FA_CREATE_ALWAYS | FA_WRITE)) {
    srcFile.close();
    return false;
  }
  src = &srcFile;
  dest = &destFile;
#else
  File srcFile = _sd.open(indexFilename, FILE_READ);
  if (!srcFile) return false;
  // Truncate, as FA_CREATE_ALWAYS does: a failed rewrite can leave tmpFilename
  // behind, and FILE_WRITE would append to it
  File destFile = _sd.open(tmpFilename, O_WRONLY | O_CREAT | O_TRUNC);
  if (!destFile) {
    srcFile.close();
    return false;
  }
  src = &srcFile;
  dest = &destFile;
#endif
  char prevKey[getBufferSize()];
  IndexScanFilters::DedupeCapture dedupe(filter, statePtr, prevKey);
  ChecksumReader reader(src);
  ChecksumWriter writer(dest);
  _streams.pipe(&reader, &writer, IndexScanFilters::idxDedupeFilter, false, &dedupe);
  // A filter stops the rewrite only to abort it, so tmpFilename is incomplete
  bool written = !dedupe.stopped && reader.verify();
  if (written && lineAtEnd && !(lineAlreadyPlaced && *lineAlreadyPlaced)) {
    StreamableManager::DestinationStream out(&writer);
    out.println(lineAtEnd);
  }
  written = written && writer.finish();
#if defined(__SDSTORAGE_TEST)
  StringStream* ss = static_cast<StringStream*>(src);
  delete ss;
#else
  srcFile.close();
  bool closed = destFile.close();
  written = written && closed;
#endif
  return written;
}

/*
 * IndexFile is the backend's file type: a Stream with seek(), position()
 * and size().
 */
template <typename IndexFile>
bool StorageProvider::_scanIndexFileFrom(IndexFile& file, const char* startKey,
      StreamableManager::FilterFunction filter, void* statePtr) {
  bool success = file.seek(_findSearchStart(file, startKey));
  if (success) {
    _streams.pipe(&file, nullptr, filter, false, statePtr);
  }
  return success;
}

/*
 * A binary search by byte offset for where a scan for key should start:
 * the start of a line, with every line before it holding a smaller key.
 * Lines vary in length, so each probe lands inside a line and moves on to
 * the start of the next one.
 */
template <typename IndexFile>
uint32_t StorageProvider::_findSearchStart(IndexFile& file, const char* key) {
  uint32_t start = 0;
  // end only bounds the search: the scan from start reads past it as far
  // as it needs to.
  uint32_t end = isEmpty(key) ? 0 : file.size();
  bool keyFound = false;
  // A line longer than SEARCH_WINDOW can move start past end
  while (!keyFound && end > start && end - start > SEARCH_WINDOW) {
    uint32_t middle = start + (end - start) / 2;
    uint32_t lineStart = end;
    // From one byte back, so a line that starts at middle isn't skipped
    if (file.seek(middle - 1)) {
      int c = 0;
      while (c != '\n' && c != -1) {
        c = file.read();
      }
      lineStart = file.position();
    }
    if (lineStart >= end) {
      end = middle;
    } else {
      IndexScanFilters::KeyOrder keyOrder(key);
      _streams.pipe(&file, nullptr, IndexScanFilters::idxCompareKeyFilter, false, &keyOrder);
      if (keyOrder.order > 0) {
        start = file.position();
      } else if (keyOrder.order == 0) {
        start = lineStart;
        keyFound = true;
      } else {
        end = lineStart;
      }
    }
  }
  return start;
}

// A scan reads only part of an index, so it can't check the checksum. It
// stops at the trailer instead.
bool StorageProvider::_scanIndexFrom(const char* indexFilename, const char* startKey,
      StreamableManager::FilterFunction filter, void* statePtr, void* testState) {
  (void)testState;  // used by the test build's mock
#if defined(__SDSTORAGE_TEST)
  MockIndexFile* file = _sd.readIndexFile(indexFilename, testState);
  bool success = false;
  if (file) {
    ContentBoundFile<MockIndexFile> content(*file);
    success = _scanIndexFileFrom(content, startKey, filter, statePtr);
  }
  delete file;
#elif defined(NO_ARDUINO)
  File file;
  bool success = false;
  if (file.open(indexFilename, FA_READ)) {
    ContentBoundFile<File> content(file);
    success = _scanIndexFileFrom(content, startKey, filter, statePtr);
  }
  file.close();
#else
  File file = _sd.open(indexFilename, FILE_READ);
  bool success = false;
  if (file) {
    ContentBoundFile<File> content(file);
    success = _scanIndexFileFrom(content, startKey, filter, statePtr);
  }
  file.close();
#endif
  return success;
}

