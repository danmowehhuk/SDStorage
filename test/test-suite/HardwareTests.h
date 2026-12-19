// test/test-suite/HardwareTests.h
//
// The hardware tests, shared by the Arduino suite (test-suite.ino) and the
// AVR suite (../test-suite-avr/test-suite-avr.cpp). Each includes this
// header after its own includes, and supplies:
//   - the card primitives declared below, which reach the card directly,
//     bypassing SDStorage
//   - the SDStorage instance, built with errFunction()
//   - its tests[] list
// Card paths passed to the primitives are absolute, e.g. "/TESTROOT/file.dat".
#ifndef _HardwareTests_h
#define _HardwareTests_h

#include <SDStorage.h>
#include <StreamableDTO.h>
#include <TestTool.h>
#include <sdstorage/FileChecksum.h>
#include "SDStorageTestHelper.h"

bool cardExists(const char* path);
bool cardMkdir(const char* path);
// Adds newPath as a second entry for oldPath's chain, as a rename cut short
// leaves them. False where the card library can't.
bool cardLink(const char* oldPath, const char* newPath);
bool cardRemove(const char* path);
// Removes an empty directory
bool cardRmdir(const char* path);
// True if the directory holds nothing
bool cardDirEmpty(const char* path);
bool cardFreeClusters(uint32_t* count);
// Reads path into buffer, null-terminated
bool cardRead(const char* path, char* buffer, size_t bufferSize);
// Writes a file in chunks: cardWriteBegin() creates or replaces it
bool cardWriteBegin(const char* path);
bool cardWriteChunk(const char* text);
bool cardWriteEnd();

extern SDStorage sdStorage;

bool didBegin = false;
bool beginSuccess = false;
bool errThrown = false;
void errFunction() {
  errThrown = true;
}

SDStorageTestHelper helper;

void before() {
  if (!didBegin) {
    beginSuccess = sdStorage.begin();
    didBegin = true;
  }
}

// Writes text to path, replacing the file
bool cardWrite(const char* path, const char* text) {
  bool success = cardWriteBegin(path);
  success = success && cardWriteChunk(text);
  return cardWriteEnd() && success;
}

// Write a file as SDStorage does, ending with its checksum trailer:
// checkedWriteBegin(), checkedWriteChunk() for each piece, then
// checkedWriteEnd().
uint32_t checkedCrc = FileChecksum::INITIAL;

bool checkedWriteBegin(const char* path) {
  checkedCrc = FileChecksum::INITIAL;
  return cardWriteBegin(path);
}

bool checkedWriteChunk(const char* text) {
  for (const char* p = text; *p; p++) {
    FileChecksum::update(&checkedCrc, (uint8_t)*p);
  }
  return cardWriteChunk(text);
}

bool checkedWriteEnd() {
  char trailer[FileChecksum::TRAILER_LENGTH + 1];
  FileChecksum::formatTrailer(checkedCrc, trailer);
  bool written = cardWriteChunk(trailer);
  return cardWriteEnd() && written;
}

bool cardWriteChecked(const char* path, const char* text) {
  bool written = checkedWriteBegin(path);
  written = written && checkedWriteChunk(text);
  return checkedWriteEnd() && written;
}

// Whether the file at path holds content followed by its valid trailer.
bool cardHoldsChecked(const char* path, const char* content) {
  char actual[64];
  char expected[64];
  uint32_t crc = FileChecksum::INITIAL;
  for (const char* p = content; *p; p++) {
    FileChecksum::update(&crc, (uint8_t)*p);
  }
  bool fits = strlen(content) + FileChecksum::TRAILER_LENGTH < sizeof(expected);
  if (fits) {
    strcpy(expected, content);
    FileChecksum::formatTrailer(crc, expected + strlen(content));
  }
  return fits && cardRead(path, actual, sizeof(actual)) && strcmp(actual, expected) == 0;
}

// Writes content to path with its trailer, as SDStorage writes it,
// replacing the file
bool writeCardFile(const char* path, const FlashStr* content) {
  char text[48];
  strncpy_P(text, reinterpret_cast<const char*>(content), sizeof(text) - 1);
  text[sizeof(text) - 1] = '\0';
  return cardWriteChecked(path, text);
}

void testBegin(TestInvocation* t) {
  t->setName(F("SDStorage initialization"));
  t->verify(beginSuccess, F("begin() failed"));
}

void testExists_absentFile(TestInvocation* t) {
  t->setName(F("exists() reports false for an absent file"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  t->verify(!sdStorage.exists(F("nope.dat")), F("nope.dat should not exist"));
}

void testMkdir(TestInvocation* t) {
  t->setName(F("mkdir() creates a directory"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRmdir("/TESTROOT/mydir");

  t->verify(!sdStorage.exists(F("mydir")), F("mydir already exists"));
  if (!t->passed()) return;
  t->verify(sdStorage.mkdir(F("mydir")), F("mkdir failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.exists(F("mydir")), F("mydir not found after mkdir"));
  if (!t->passed()) return;

  // cleanup
  t->verify(cardRmdir("/TESTROOT/mydir"), F("rmdir failed"));
  if (!t->passed()) return;
  t->verify(!sdStorage.exists(F("mydir")), F("mydir not erased"));
}

void testSaveLoadErase(TestInvocation* t) {
  t->setName(F("save()/load()/erase() round-trip a StreamableDTO"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.erase(F("file1.dat"));

  StreamableDTO dtoIn;
  dtoIn.put(F("abc"), F("def"));
  t->verify(!sdStorage.exists(F("file1.dat")), F("file1.dat already exists"));
  if (!t->passed()) return;
  // save() writes to a tmp file then renames it into place on commit,
  // exercising StorageProvider's _rename as well as _writeToStream.
  t->verify(sdStorage.save(F("file1.dat"), &dtoIn), F("save failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.exists(F("file1.dat")), F("saved file not found"));
  if (!t->passed()) return;
  t->verify(cardHoldsChecked("/TESTROOT/file1.dat", "abc=def\n"), F("file1.dat on the card isn't its content and trailer"));

  StreamableDTO dtoOut;
  t->verify(sdStorage.load(F("file1.dat"), &dtoOut) == sdstorage::FileStatus::OK, F("load failed"));
  if (!t->passed()) return;
  t->verifyEqual(dtoOut.get(F("abc")), F("def"));

  t->verify(sdStorage.erase(F("file1.dat")), F("erase failed"));
  if (!t->passed()) return;
  t->verify(!sdStorage.exists(F("file1.dat")), F("file1.dat not erased"));
}

void testLoad_statusesOnCard(TestInvocation* t) {
  t->setName(F("load() reports OK, MISSING or DAMAGED for files on the card"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.erase(F("lstat1.dat"));
  sdStorage.erase(F("lstat2.dat"));
  StreamableDTO dtoIn;
  dtoIn.put(F("abc"), F("def"));
  t->verify(sdStorage.save(F("lstat1.dat"), &dtoIn), F("save failed"));
  if (!t->passed()) return;
  StreamableDTO dtoOut;
  t->verify(sdStorage.load(F("lstat1.dat"), &dtoOut) == sdstorage::FileStatus::OK, F("expected OK"));
  t->verify(sdStorage.load(F("lstat2.dat"), &dtoOut) == sdstorage::FileStatus::MISSING, F("expected MISSING"));
  // Written without a checksum line, as a cut-short or foreign file would be
  t->verify(cardWrite("/TESTROOT/lstat2.dat", "abc=def\n"), F("couldn't write lstat2.dat"));
  if (!t->passed()) return;
  t->verify(sdStorage.load(F("lstat2.dat"), &dtoOut) == sdstorage::FileStatus::DAMAGED, F("expected DAMAGED"));
  // A well-formed checksum line that doesn't match
  t->verify(cardWrite("/TESTROOT/lstat2.dat", "abc=def\n#00000000\n"), F("couldn't rewrite lstat2.dat"));
  if (!t->passed()) return;
  t->verify(sdStorage.load(F("lstat2.dat"), &dtoOut) == sdstorage::FileStatus::DAMAGED,
      F("expected DAMAGED for a checksum that doesn't match"));
  cardRemove("/TESTROOT/lstat1.dat");
  cardRemove("/TESTROOT/lstat2.dat");
}

void testSimpleStorage(TestInvocation* t) {
  t->setName(F("Simple storage writes, overwrites and reads a file"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  SimpleSDStorage* simple = sdStorage.getSimpleSDStorage();
  sdStorage.erase(F("simple.txt"));
  char buffer[16];

  t->verify(!simple->read(F("simple.txt"), buffer, sizeof(buffer)), F("Read of a missing file should fail"));
  t->verify(simple->write(F("simple.txt"), "ABCD1234"), F("Write failed"));
  t->verify(simple->read(F("simple.txt"), buffer, sizeof(buffer)), F("Read failed"));
  if (!t->passed()) return;
  t->verifyEqual(buffer, F("ABCD1234"));
  // A shorter text replaces the old one rather than writing over its start.
  t->verify(simple->write(F("simple.txt"), "XY"), F("Overwrite failed"));
  t->verify(simple->read(F("simple.txt"), buffer, sizeof(buffer)), F("Read after overwrite failed"));
  if (!t->passed()) return;
  t->verifyEqual(buffer, F("XY"));
  t->verify(!simple->read(F("simple.txt"), buffer, 2), F("Read into a buffer too small should fail"));
  t->verifyEqual(buffer, F(""), F("A failed read should leave the buffer empty"));
  t->verify(!simple->read(F("~WORK"), buffer, sizeof(buffer)), F("Read of a directory should fail"));

  // cleanup
  t->verify(sdStorage.erase(F("simple.txt")), F("Erase failed"));
}

void testSimpleStorage_makesDirs(TestInvocation* t) {
  t->setName(F("Simple storage makes the directories a write needs"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  SimpleSDStorage* simple = sdStorage.getSimpleSDStorage();
  sdStorage.erase(F("dir1/dir2/simple.txt"));
  cardRmdir("/TESTROOT/dir1/dir2");
  cardRmdir("/TESTROOT/dir1");
  char buffer[16];

  t->verify(!sdStorage.exists(F("dir1")), F("dir1 already exists"));
  t->verify(simple->write(F("dir1/dir2/simple.txt"), "ABCD1234"), F("Write failed"));
  t->verify(simple->read(F("dir1/dir2/simple.txt"), buffer, sizeof(buffer)), F("Read failed"));
  if (!t->passed()) return;
  t->verifyEqual(buffer, F("ABCD1234"));
  t->verify(simple->write(F("dir1/dir2/simple.txt"), "XY"), F("Write to existing directories failed"));
  t->verify(simple->read(F("dir1/dir2/simple.txt"), buffer, sizeof(buffer)), F("Read after overwrite failed"));
  if (!t->passed()) return;
  t->verifyEqual(buffer, F("XY"));

  // cleanup
  t->verify(sdStorage.erase(F("dir1/dir2/simple.txt")), F("Erase failed"));
  t->verify(cardRmdir("/TESTROOT/dir1/dir2"), F("rmdir of dir2 failed"));
  t->verify(cardRmdir("/TESTROOT/dir1"), F("rmdir of dir1 failed"));
}

void testPurge(TestInvocation* t) {
  t->setName(F("purge() empties the root and keeps working dirs"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  StreamableDTO dto;
  dto.put(F("abc"), F("def"));
  t->verify(sdStorage.save(F("purge1.dat"), &dto), F("save failed"));
  t->verify(sdStorage.mkdir(F("purgedir")), F("mkdir failed"));
  t->verify(sdStorage.mkdir(F("purgedir/sub")), F("nested mkdir failed"));
  t->verify(sdStorage.save(F("purgedir/sub/purge2.dat"), &dto), F("nested save failed"));
  if (!t->passed()) return;

  t->verify(sdStorage.purge(), F("purge failed"));
  if (!t->passed()) return;
  t->verify(!sdStorage.exists(F("purge1.dat")), F("purge1.dat not purged"));
  t->verify(!sdStorage.exists(F("purgedir")), F("purgedir not purged"));
  t->verify(sdStorage.exists(F("~IDX")), F("~IDX not recreated"));
  t->verify(sdStorage.exists(F("~WORK")), F("~WORK not recreated"));
  t->verify(sdStorage.exists(F("~SEQ")), F("~SEQ not recreated"));
}

void testIndexUpsertLookupRemove(TestInvocation* t) {
  t->setName(F("idxUpsert()/idxLookup()/idxRemove() round-trip"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx1.idx");

  Index myIdx(F("idx1"));
  // First upsert creates the index file (_writeNewIndex); second
  // upsert appends a new key to an existing index (_updateIndex).
  IndexEntry entry1(F("abc"), F("def"));
  t->verify(sdStorage.idxUpsert(myIdx, &entry1), F("first upsert failed"));
  if (!t->passed()) return;
  IndexEntry entry2(F("ghi"), F("jkl"));
  t->verify(sdStorage.idxUpsert(myIdx, &entry2), F("second upsert failed"));
  if (!t->passed()) return;

  // idxHasKey()/idxLookup() both scan the index via _scanIndexFrom.
  t->verify(sdStorage.idxHasKey(myIdx, "abc"), F("key 'abc' not found"));
  t->verify(sdStorage.idxHasKey(myIdx, "ghi"), F("key 'ghi' not found"));
  char buf[10];
  t->verify(sdStorage.idxLookup(myIdx, "abc", buf, 10), F("lookup failed"));
  t->verifyEqual(buf, F("def"));

  // Removal also goes through _updateIndex, rewriting the index
  // without the removed key.
  t->verify(sdStorage.idxRemove(myIdx, "abc"), F("remove failed"));
  if (!t->passed()) return;
  t->verify(!sdStorage.idxHasKey(myIdx, "abc"), F("key 'abc' still present after remove"));
  t->verify(sdStorage.idxHasKey(myIdx, "ghi"), F("key 'ghi' unexpectedly removed too"));

  // cleanup
  cardRemove("/TESTROOT/~IDX/idx1.idx");
}

static const char IDX6_PATH[] = "/TESTROOT/~IDX/idx6.idx";

// A write to idx6 that must fail and leave its lines exactly as they were
void verifyIdx6WriteFails(TestInvocation* t, const FlashStr* lines, bool (*write)(Index)) {
  t->verify(writeCardFile(IDX6_PATH, lines), F("writing the index failed"));
  if (!t->passed()) return;
  t->verify(!write(Index(F("idx6"))), F("the write should have failed"));
  char expected[48];
  strncpy_P(expected, reinterpret_cast<const char*>(lines), sizeof(expected) - 1);
  expected[sizeof(expected) - 1] = '\0';
  t->verify(cardHoldsChecked(IDX6_PATH, expected), F("the index changed"));
  cardRemove(IDX6_PATH);
}

void testIdxRename_toExistingLaterKey(TestInvocation* t) {
  t->setName(F("idxRename() onto an existing later key fails, keeping the index"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  verifyIdx6WriteFails(t, F("ear=3\negg=45\nfan=1\ngum=7\n"),
      [](Index idx) { return sdStorage.idxRename(idx, "ear", "fan"); });
}

void testIdxRename_toExistingEarlierKey(TestInvocation* t) {
  t->setName(F("idxRename() onto an existing earlier key fails, keeping the index"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  verifyIdx6WriteFails(t, F("ear=3\negg=45\nfan=1\ngum=7\n"),
      [](Index idx) { return sdStorage.idxRename(idx, "fan", "ear"); });
}

void testIdxUpsert_stopsAtEmptyKey(TestInvocation* t) {
  t->setName(F("idxUpsert() past a line with no key fails, keeping the index"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  verifyIdx6WriteFails(t, F("ear=3\n=x\nfan=1\n"), [](Index idx) {
    IndexEntry entry(F("gum"), F("2"));
    return sdStorage.idxUpsert(idx, &entry);
  });
}

void testTransaction_writeAfterFailedRename(TestInvocation* t) {
  t->setName(F("A failed idxRename() leaves the transaction's index intact"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  t->verify(writeCardFile(IDX6_PATH, F("ear=3\negg=45\nfan=1\n")), F("writing the index failed"));
  if (!t->passed()) return;

  Index myIdx(F("idx6"));
  Transaction* txn = sdStorage.beginTxn(myIdx);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  t->verify(!sdStorage.idxRename(myIdx, "fan", "ear", txn), F("rename onto an earlier key should have failed"));
  t->verify(!sdStorage.idxRename(myIdx, "ear", "fan", txn), F("rename onto a later key should have failed"));
  IndexEntry entry(F("gum"), F("7"));
  t->verify(sdStorage.idxUpsert(myIdx, &entry, txn), F("upsert after the failed renames failed"));
  t->verify(sdStorage.commitTxn(txn), F("commitTxn failed"));
  if (!t->passed()) return;

  t->verify(cardHoldsChecked(IDX6_PATH, "ear=3\negg=45\nfan=1\ngum=7\n"), F("the committed index is wrong"));
  cardRemove(IDX6_PATH);
}

// An index of the keys key000 to key199, in lines "keyNNN=NNN" (11 bytes
// each, 2200 in all, then the trailer), written straight to the card. It's
// large enough that lookups search it before scanning.
const uint16_t LARGE_INDEX_KEYS = 200;

void testIdx_largeIndex(TestInvocation* t) {
  t->setName(F("Index lookups and prefix search in a large index"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  t->verify(checkedWriteBegin("/TESTROOT/~IDX/idx5.idx"), F("opening the index failed"));
  if (!t->passed()) return;
  char line[12]; // Enough for "key199=199\n" + null terminator
  bool allWritten = true;
  for (uint16_t i = 0; i < LARGE_INDEX_KEYS; i++) {
    snprintf_P(line, sizeof(line), PSTR("key%03u=%03u\n"), i, i);
    allWritten &= checkedWriteChunk(line);
  }
  allWritten &= checkedWriteEnd();
  t->verify(allWritten, F("writing the index failed"));
  if (!t->passed()) return;

  Index myIdx(F("idx5"));
  char key[8]; // Enough for "key199x" + null terminator
  bool everyKeyFound = true;
  bool noKeyBetweenFound = true;
  for (uint16_t i = 0; i < LARGE_INDEX_KEYS; i++) {
    snprintf_P(key, sizeof(key), PSTR("key%03u"), i);
    everyKeyFound &= sdStorage.idxHasKey(myIdx, key);
    snprintf_P(key, sizeof(key), PSTR("key%03ux"), i);
    noKeyBetweenFound &= !sdStorage.idxHasKey(myIdx, key);
  }
  t->verify(everyKeyFound, F("a key in the index wasn't found"));
  t->verify(noKeyBetweenFound, F("a key between two keys was found"));
  t->verify(!sdStorage.idxHasKey(myIdx, "a"), F("a key before the first was found"));
  char value[4]; // Enough for "137" + null terminator
  t->verify(sdStorage.idxLookup(myIdx, "key137", value, sizeof(value)), F("lookup failed"));
  t->verifyEqual(value, F("137"));

  sdstorage::SearchResults results("key05");
  t->verify(sdStorage.idxPrefixSearch(myIdx, &results), F("prefix search failed"));
  t->verify(!results.trieMode, F("prefix search switched to trie mode"));
  uint8_t matches = 0;
  for (sdstorage::KeyValue* kv = results.matchResult; kv; kv = kv->next) {
    snprintf_P(key, sizeof(key), PSTR("key05%u"), matches);
    t->verifyEqual(kv->key, key, F("wrong prefix match"));
    matches++;
  }
  t->verify(matches == 10, F("prefix search should match key050 to key059"));

  // cleanup
  cardRemove("/TESTROOT/~IDX/idx5.idx");
}

void testTransaction_erase(TestInvocation* t) {
  t->setName(F("erase() in a transaction deletes on commit"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  StreamableDTO dto;
  dto.put(F("abc"), F("def"));
  t->verify(sdStorage.save(F("txnerase.dat"), &dto), F("save failed"));
  if (!t->passed()) return;

  Transaction* txn = sdStorage.beginTxn(F("txnerase.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.erase(F("txnerase.dat"), txn), F("erase failed"));
  t->verify(sdStorage.commitTxn(txn), F("commit failed"));
  t->verify(!sdStorage.exists(F("txnerase.dat")), F("txnerase.dat not deleted"));
}

void testIdxRename_toLastKey(TestInvocation* t) {
  t->setName(F("idxRename() to a key that sorts last"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx4.idx");

  Index myIdx(F("idx4"));
  IndexEntry entryA(F("abc"), F("1"));
  IndexEntry entryB(F("def"), F("2"));
  t->verify(sdStorage.idxUpsert(myIdx, &entryA), F("upsert abc failed"));
  t->verify(sdStorage.idxUpsert(myIdx, &entryB), F("upsert def failed"));
  if (!t->passed()) return;

  t->verify(sdStorage.idxRename(myIdx, "abc", "xyz"), F("rename failed"));
  t->verify(!sdStorage.idxHasKey(myIdx, "abc"), F("abc still present"));
  t->verify(sdStorage.idxHasKey(myIdx, "def"), F("def lost"));
  char buf[10];
  t->verify(sdStorage.idxLookup(myIdx, "xyz", buf, 10), F("xyz not found"));
  if (t->passed()) t->verifyEqual(buf, F("1"));

  // cleanup
  cardRemove("/TESTROOT/~IDX/idx4.idx");
}

void testIdxCheck_onCard(TestInvocation* t) {
  t->setName(F("idxCheck() reports OK, DAMAGED or MISSING for an index on the card"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/chk1.idx");
  Index idx(F("chk1"));
  t->verify(sdStorage.idxCheck(idx) == sdstorage::FileStatus::MISSING, F("expected MISSING"));
  IndexEntry a(F("ant"), F("1"));
  IndexEntry b(F("bee"), F("2"));
  t->verify(sdStorage.idxUpsert(idx, &a) && sdStorage.idxUpsert(idx, &b), F("upserts failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.idxCheck(idx) == sdstorage::FileStatus::OK, F("expected OK"));
  t->verify(cardWrite("/TESTROOT/~IDX/chk1.idx", "ant=1\nbee=2\n#00000000\n"), F("couldn't overwrite the index"));
  if (!t->passed()) return;
  t->verify(sdStorage.idxCheck(idx) == sdstorage::FileStatus::DAMAGED, F("expected DAMAGED"));
  cardRemove("/TESTROOT/~IDX/chk1.idx");
}

void testSeqCheck_onCard(TestInvocation* t) {
  t->setName(F("seqCheck() reports OK, DAMAGED or MISSING, and a damaged sequence fails"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~SEQ/chk2.seq");
  Sequence seq(F("chk2"));
  t->verify(sdStorage.seqCheck(seq) == sdstorage::FileStatus::MISSING, F("expected MISSING"));
  t->verify(sdStorage.seqNext(seq) == 1, F("seqNext failed"));
  t->verify(sdStorage.seqCheck(seq) == sdstorage::FileStatus::OK, F("expected OK"));
  t->verify(cardWrite("/TESTROOT/~SEQ/chk2.seq", "v=1\n#00000000\n"), F("couldn't overwrite the sequence"));
  if (!t->passed()) return;
  t->verify(sdStorage.seqCheck(seq) == sdstorage::FileStatus::DAMAGED, F("expected DAMAGED"));
  errThrown = false;
  t->verify(sdStorage.seqNext(seq) == 0, F("seqNext of a damaged sequence should fail"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verify(sdStorage.seqCheck(seq) == sdstorage::FileStatus::DAMAGED, F("the failed seqNext wrote over it"));
  cardRemove("/TESTROOT/~SEQ/chk2.seq");
}

// Gathers listDir()'s names as "NAME,".
bool gatherNames(const char* name, bool isDir, void* context) {
  (void)isDir;
  char* names = static_cast<char*>(context);
  strncat(names, name, 63 - strlen(names));
  strncat(names, ",", 63 - strlen(names));
  return true;
}

void testListDir_onCard(TestInvocation* t) {
  t->setName(F("listDir() reports every file in a directory on the card"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.mkdir(F("LISTD"));
  StreamableDTO dto;
  dto.put(F("abc"), F("def"));
  t->verify(sdStorage.save(F("LISTD/A.DAT"), &dto) && sdStorage.save(F("LISTD/B.DAT"), &dto)
      && sdStorage.save(F("LISTD/C.DAT"), &dto), F("saves failed"));
  if (!t->passed()) return;
  char names[64] = "";
  t->verify(sdStorage.listDir(F("LISTD"), gatherNames, names), F("listDir failed"));
  t->verify(strstr(names, "A.DAT,") && strstr(names, "B.DAT,") && strstr(names, "C.DAT,"),
      F("expected A.DAT, B.DAT and C.DAT"));
  t->verify(strlen(names) == strlen("A.DAT,B.DAT,C.DAT,"), F("expected each name once"));
  sdStorage.erase(F("LISTD/A.DAT"));
  sdStorage.erase(F("LISTD/B.DAT"));
  sdStorage.erase(F("LISTD/C.DAT"));
  cardRmdir("/TESTROOT/LISTD");
}

void testIdxClear_rebuildsDamagedIndex(TestInvocation* t) {
  t->setName(F("idxClear() and upserts in one transaction rebuild a damaged index"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  t->verify(cardWrite("/TESTROOT/~IDX/chk3.idx", "ant=1\n#00000000\n"), F("couldn't write a damaged index"));
  if (!t->passed()) return;
  Index idx(F("chk3"));
  t->verify(sdStorage.idxCheck(idx) == sdstorage::FileStatus::DAMAGED, F("expected DAMAGED"));
  Transaction* txn = sdStorage.beginTxn(idx);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  IndexEntry a(F("ant"), F("1"));
  IndexEntry b(F("bee"), F("2"));
  bool rebuilt = sdStorage.idxClear(idx, txn) && sdStorage.idxUpsert(idx, &a, txn)
      && sdStorage.idxUpsert(idx, &b, txn);
  t->verify(rebuilt, F("clear or upserts failed"));
  t->verify(rebuilt ? sdStorage.commitTxn(txn) : sdStorage.abortTxn(txn), F("commit failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.idxCheck(idx) == sdstorage::FileStatus::OK, F("expected OK after the rebuild"));
  char value[8];
  t->verify(sdStorage.idxLookup(idx, "ant", value, sizeof(value)) && strcmp(value, "1") == 0, F("ant not found"));
  t->verify(sdStorage.idxLookup(idx, "bee", value, sizeof(value)) && strcmp(value, "2") == 0, F("bee not found"));
  cardRemove("/TESTROOT/~IDX/chk3.idx");
}

void testSeqCurrentNext(TestInvocation* t) {
  t->setName(F("seqCurrent()/seqNext() round-trip"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~SEQ/seq1.seq");

  // A sequence must be advanced with seqNext() at least once before
  // seqCurrent() can be called on it - reading it first is a usage error.
  Sequence mySeq(F("seq1"));
  t->verify(sdStorage.seqNext(mySeq) == 1, F("Expected 1"));
  t->verify(sdStorage.seqNext(mySeq) == 2, F("Expected 2"));
  t->verify(sdStorage.seqCurrent(mySeq) == 2, F("current() after two next() calls should be 2"));

  cardRemove("/TESTROOT/~SEQ/seq1.seq");
}

void testSeqPeekNext_matchesNextInTxn(TestInvocation* t) {
  t->setName(F("seqPeekNext() names the value seqNext() then returns in a transaction"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~SEQ/seq3.seq");

  Sequence mySeq(F("seq3"));
  uint64_t peeked = sdStorage.seqPeekNext(mySeq);
  t->verify(peeked == 1, F("a new sequence should peek 1"));
  t->verify(!sdStorage.exists(F("~SEQ/seq3.seq")), F("peeking should not create the sequence"));
  Transaction* txn = sdStorage.beginTxn(mySeq);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.seqNext(mySeq, txn) == peeked, F("seqNext should return the peeked value"));
  t->verify(sdStorage.commitTxn(txn), F("commitTxn failed"));
  t->verify(sdStorage.seqPeekNext(mySeq) == 2, F("should peek 2 after the commit"));
  t->verify(sdStorage.seqCurrent(mySeq) == 1, F("peeking should not advance the sequence"));

  cardRemove("/TESTROOT/~SEQ/seq3.seq");
}

void testFsckRecoversStaleTransaction(TestInvocation* t) {
  t->setName(F("begin() (fsck) recovers a stale, never-committed transaction"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.erase(F("orphan.dat"));

  // Simulate a power loss mid-transaction: beginTxn() writes a real
  // .txn marker file to ~WORK immediately, before any save() happens.
  // Deliberately never commit, abort, or delete this Transaction - a
  // real crash wouldn't either, and recovering from exactly this is
  // fsck()'s job on the next begin().
  Transaction* txn = sdStorage.beginTxn(F("orphan.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  // Re-running begin() re-runs fsck(), which must roll back the
  // abandoned transaction by deleting its leftover .txn file. This
  // exercises deleting a directory entry
  // while that same directory's read cursor is still open - the
  // single highest-risk, previously-unexercised path in this port.
  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.getRecoveryResult() == SDStorage::RecoveryResult::ROLLED_BACK, F("expected ROLLED_BACK"));
  t->verify(!sdStorage.exists(F("orphan.dat")), F("orphan.dat should not exist (txn was never committed)"));

  // ~WORK should be empty again - no leftover transaction artifacts.
  t->verify(cardDirEmpty("/TESTROOT/~WORK"), F("~WORK not empty after recovery"));
}

void testTransaction_repeatFileEdit(TestInvocation* t) {
  t->setName(F("Edit the same file twice in one transaction, interleaved with another file"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.erase(F("file2.dat"));
  sdStorage.erase(F("file3.dat"));

  Transaction* txn = sdStorage.beginTxn(F("file2.dat"), F("file3.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  StreamableDTO dtoA1;
  dtoA1.put(F("step"), F("1"));
  t->verify(sdStorage.save(F("file2.dat"), &dtoA1, txn), F("first save of file2 failed"));
  if (!t->passed()) return;

  StreamableDTO dtoB;
  dtoB.put(F("b"), F("1"));
  t->verify(sdStorage.save(F("file3.dat"), &dtoB, txn), F("save of file3 failed"));
  if (!t->passed()) return;

  // Reload file2 through the still-open transaction - this must see the
  // first save's content, not the pristine original.
  StreamableDTO dtoA2;
  t->verify(sdStorage.load(F("file2.dat"), &dtoA2, nullptr, txn) == sdstorage::FileStatus::OK, F("reload of file2 within the transaction failed"));
  if (!t->passed()) return;
  t->verifyEqual(dtoA2.get(F("step")), F("1"), F("reload within the transaction lost the first edit"));
  dtoA2.put(F("step"), F("2"));
  t->verify(sdStorage.save(F("file2.dat"), &dtoA2, txn), F("second save of file2 failed"));
  if (!t->passed()) return;

  t->verify(sdStorage.commitTxn(txn), F("commitTxn failed"));
  if (!t->passed()) return;

  StreamableDTO finalA;
  t->verify(sdStorage.load(F("file2.dat"), &finalA) == sdstorage::FileStatus::OK, F("final load of file2 failed"));
  if (!t->passed()) return;
  t->verifyEqual(finalA.get(F("step")), F("2"), F("committed file2 does not reflect both edits"));
  StreamableDTO finalB;
  t->verify(sdStorage.load(F("file3.dat"), &finalB) == sdstorage::FileStatus::OK, F("final load of file3 failed"));
  t->verifyEqual(finalB.get(F("b")), F("1"), F("committed file3 is incorrect"));

  // cleanup
  sdStorage.erase(F("file2.dat"));
  sdStorage.erase(F("file3.dat"));
}

void testTransaction_repeatFileAndIndexEdits(TestInvocation* t) {
  t->setName(F("Repeated file and index edits, interleaved, in one transaction"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx2.idx");
  sdStorage.erase(F("file4.dat"));
  sdStorage.erase(F("file5.dat"));

  Index myIdx(F("idx2"));
  Transaction* txn = sdStorage.beginTxn(myIdx, F("file4.dat"), F("file5.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  StreamableDTO dtoA;
  dtoA.put(F("n"), F("1"));
  t->verify(sdStorage.save(F("file4.dat"), &dtoA, txn), F("save of file4 (edit 1) failed"));
  if (!t->passed()) return;
  IndexEntry entryA(F("file4"), F("1"));
  t->verify(sdStorage.idxUpsert(myIdx, &entryA, txn), F("first index upsert failed"));
  if (!t->passed()) return;

  StreamableDTO dtoB;
  dtoB.put(F("n"), F("1"));
  t->verify(sdStorage.save(F("file5.dat"), &dtoB, txn), F("save of file5 failed"));
  if (!t->passed()) return;

  StreamableDTO dtoA2;
  t->verify(sdStorage.load(F("file4.dat"), &dtoA2, nullptr, txn) == sdstorage::FileStatus::OK, F("reload of file4 within the transaction failed"));
  if (!t->passed()) return;
  t->verifyEqual(dtoA2.get(F("n")), F("1"), F("reload of file4 within the transaction lost the first edit"));
  dtoA2.put(F("n"), F("2"));
  t->verify(sdStorage.save(F("file4.dat"), &dtoA2, txn), F("save of file4 (edit 2) failed"));
  if (!t->passed()) return;
  IndexEntry entryA2(F("file4"), F("2"));
  t->verify(sdStorage.idxUpsert(myIdx, &entryA2, txn), F("second index upsert (same key) failed"));
  if (!t->passed()) return;

  t->verify(sdStorage.commitTxn(txn), F("commitTxn failed"));
  if (!t->passed()) return;

  StreamableDTO finalA;
  t->verify(sdStorage.load(F("file4.dat"), &finalA) == sdstorage::FileStatus::OK, F("final load of file4 failed"));
  if (!t->passed()) return;
  t->verifyEqual(finalA.get(F("n")), F("2"), F("committed file4 does not reflect both edits"));
  StreamableDTO finalB;
  t->verify(sdStorage.load(F("file5.dat"), &finalB) == sdstorage::FileStatus::OK, F("final load of file5 failed"));
  t->verifyEqual(finalB.get(F("n")), F("1"), F("committed file5 is incorrect"));
  char buf[10];
  t->verify(sdStorage.idxLookup(myIdx, "file4", buf, 10), F("index lookup failed"));
  t->verifyEqual(buf, F("2"), F("index does not reflect the second upsert"));

  // cleanup
  cardRemove("/TESTROOT/~IDX/idx2.idx");
  sdStorage.erase(F("file4.dat"));
  sdStorage.erase(F("file5.dat"));
}

void testTransaction_repeatFileIndexAndSequenceEdits(TestInvocation* t) {
  t->setName(F("Repeated file, index, and sequence edits, interleaved, in one transaction"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx3.idx");
  cardRemove("/TESTROOT/~SEQ/seq2.seq");
  sdStorage.erase(F("file6.dat"));
  sdStorage.erase(F("file7.dat"));

  // This is the original motivating scenario for this whole fix: a
  // transaction spanning two files, one index, and one sequence, where
  // the sequence is advanced twice and the index is upserted twice (once
  // per advance) - getReadSource() has to keep every one of those staged
  // edits straight, interleaved, in a single still-open transaction.
  Index myIdx(F("idx3"));
  Sequence mySeq(F("seq2"));
  Transaction* txn = sdStorage.beginTxn(mySeq, myIdx, F("file6.dat"), F("file7.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  // First sequence advance, tagging file6 with the resulting id.
  uint64_t seq1 = sdStorage.seqNext(mySeq, txn);
  t->verify(seq1 == 1, F("first seqNext failed or returned the wrong value"));
  if (!t->passed()) return;
  StreamableDTO dtoA;
  dtoA.put(F("seqId"), F("1"));
  t->verify(sdStorage.save(F("file6.dat"), &dtoA, txn), F("save of file6 (edit 1) failed"));
  if (!t->passed()) return;
  // seq1 == 1, just asserted above - index the file by its (string) id.
  IndexEntry entryA(F("file6"), F("1"));
  t->verify(sdStorage.idxUpsert(myIdx, &entryA, txn), F("first index upsert failed"));
  if (!t->passed()) return;

  StreamableDTO dtoB;
  dtoB.put(F("n"), F("1"));
  t->verify(sdStorage.save(F("file7.dat"), &dtoB, txn), F("save of file7 failed"));
  if (!t->passed()) return;

  // Second sequence advance on the same still-open transaction - must
  // see 2, not silently repeat 1. Re-tag file6 with the new id.
  uint64_t seq2 = sdStorage.seqNext(mySeq, txn);
  t->verify(seq2 == 2, F("second seqNext on the same transaction failed or returned the wrong value"));
  if (!t->passed()) return;
  StreamableDTO dtoA2;
  t->verify(sdStorage.load(F("file6.dat"), &dtoA2, nullptr, txn) == sdstorage::FileStatus::OK, F("reload of file6 within the transaction failed"));
  if (!t->passed()) return;
  t->verifyEqual(dtoA2.get(F("seqId")), F("1"), F("reload of file6 within the transaction lost the first edit"));
  dtoA2.put(F("seqId"), F("2"));
  t->verify(sdStorage.save(F("file6.dat"), &dtoA2, txn), F("save of file6 (edit 2) failed"));
  if (!t->passed()) return;
  // seq2 == 2, just asserted above.
  IndexEntry entryA2(F("file6"), F("2"));
  t->verify(sdStorage.idxUpsert(myIdx, &entryA2, txn), F("second index upsert (same key) failed"));
  if (!t->passed()) return;

  t->verify(sdStorage.commitTxn(txn), F("commitTxn failed"));
  if (!t->passed()) return;

  t->verify(sdStorage.seqCurrent(mySeq) == 2, F("committed sequence does not reflect both advances"));
  StreamableDTO finalA;
  t->verify(sdStorage.load(F("file6.dat"), &finalA) == sdstorage::FileStatus::OK, F("final load of file6 failed"));
  if (!t->passed()) return;
  t->verifyEqual(finalA.get(F("seqId")), F("2"), F("committed file6 does not reflect both edits"));
  StreamableDTO finalB;
  t->verify(sdStorage.load(F("file7.dat"), &finalB) == sdstorage::FileStatus::OK, F("final load of file7 failed"));
  t->verifyEqual(finalB.get(F("n")), F("1"), F("committed file7 is incorrect"));
  char buf[10];
  t->verify(sdStorage.idxLookup(myIdx, "file6", buf, 10), F("index lookup failed"));
  t->verifyEqual(buf, F("2"), F("index does not reflect the second upsert"));

  // cleanup
  cardRemove("/TESTROOT/~IDX/idx3.idx");
  cardRemove("/TESTROOT/~SEQ/seq2.seq");
  sdStorage.erase(F("file6.dat"));
  sdStorage.erase(F("file7.dat"));
}

void testCreateFile_empty(TestInvocation* t) {
  t->setName(F("Create an empty file"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.erase(F("empty.dat"));

  StreamableDTO dto;
  t->verify(!sdStorage.exists(F("empty.dat")), F("File already exists"));
  t->verify(sdStorage.save(F("empty.dat"), &dto), F("Save failed"));
  t->verify(cardExists("/TESTROOT/empty.dat"), F("Saved file not found on the card"));
  t->verify(sdStorage.exists(F("empty.dat")), F("Saved file not found by SDStorage"));

  // cleanup
  t->verify(sdStorage.erase(F("empty.dat")), F("Erase failed"));
  t->verify(!sdStorage.exists(F("empty.dat")), F("empty.dat not erased"));
}

void testCreateFile_inDirectory(TestInvocation* t) {
  t->setName(F("Create a file in a directory"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  sdStorage.erase(F("dirA/myDTO.dat"));
  cardRmdir("/TESTROOT/dirA");

  StreamableDTO dto;
  t->verify(!sdStorage.exists(F("dirA")), F("dirA already exists"));
  t->verify(sdStorage.mkdir(F("dirA")), F("mkdir failed"));
  t->verify(sdStorage.save(F("dirA/myDTO.dat"), &dto), F("Save failed"));
  t->verify(cardExists("/TESTROOT/dirA/myDTO.dat"), F("Saved file not found on the card"));
  t->verify(sdStorage.exists(F("dirA/myDTO.dat")), F("Saved file not found by SDStorage"));

  // cleanup
  t->verify(sdStorage.erase(F("dirA/myDTO.dat")), F("Erase failed"));
  t->verify(!sdStorage.exists(F("dirA/myDTO.dat")), F("dirA/myDTO.dat not erased"));
  t->verify(cardRmdir("/TESTROOT/dirA"), F("rmdir of dirA failed"));
  t->verify(!sdStorage.exists(F("dirA")), F("dirA not erased"));
}

void testCreateIndex(TestInvocation* t) {
  t->setName(F("Create an index"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx7.idx");

  t->verify(!cardExists("/TESTROOT/~IDX/idx7.idx"), F("Index file already exists"));

  Index myIdx(F("idx7"));
  IndexEntry entry(F("abc"), F("def"));
  t->verify(sdStorage.idxUpsert(myIdx, &entry), F("Upsert failed"));
  t->verify(cardExists("/TESTROOT/~IDX/idx7.idx"), F("Index file not found"));

  // cleanup
  t->verify(cardRemove("/TESTROOT/~IDX/idx7.idx"), F("Erase failed"));
  t->verify(!cardExists("/TESTROOT/~IDX/idx7.idx"), F("/TESTROOT/~IDX/idx7.idx not erased"));
}

void testTransaction_success(TestInvocation* t) {
  t->setName(F("Perform successful transaction"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx8.idx");
  sdStorage.erase(F("txn.dat"));

  t->verify(!cardExists("/TESTROOT/~IDX/idx8.idx"), F("Index file already exists"));
  t->verify(!sdStorage.exists(F("txn.dat")), F("File already exists"));

  StreamableDTO dto;
  Index myIdx(F("idx8"));
  IndexEntry entry(F("abc"), F("def"));
  Transaction* txn = sdStorage.beginTxn(myIdx, F("txn.dat"));
  t->verify(txn, F("beginTxn failed"));
  t->verify(sdStorage.save(F("txn.dat"), &dto, txn), F("Save failed"));
  t->verify(sdStorage.idxUpsert(myIdx, &entry, txn), F("Index upsert failed"));

  t->verify(!cardExists("/TESTROOT/~IDX/idx8.idx"), F("Index file exists before commit"));
  t->verify(!cardExists("/TESTROOT/txn.dat"), F("File exists before commit"));
  t->verify(sdStorage.commitTxn(txn), F("commitTxn failed"));
  t->verify(cardExists("/TESTROOT/~IDX/idx8.idx"), F("Index file not created"));
  t->verify(cardExists("/TESTROOT/txn.dat"), F("File not created"));

  // cleanup
  t->verify(cardRemove("/TESTROOT/~IDX/idx8.idx"), F("Erase failed"));
  t->verify(!cardExists("/TESTROOT/~IDX/idx8.idx"), F("/TESTROOT/~IDX/idx8.idx not erased"));
  t->verify(sdStorage.erase(F("txn.dat")), F("Erase failed"));
  t->verify(!sdStorage.exists(F("txn.dat")), F("txn.dat not erased"));
}

void testTransaction_abort(TestInvocation* t) {
  t->setName(F("Abort a transaction"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  cardRemove("/TESTROOT/~IDX/idx9.idx");
  sdStorage.erase(F("abort.dat"));

  t->verify(!cardExists("/TESTROOT/~IDX/idx9.idx"), F("Index file already exists"));
  t->verify(!cardExists("/TESTROOT/abort.dat"), F("File already exists"));
  StreamableDTO dto;
  Index myIdx(F("idx9"));
  IndexEntry entry(F("abc"), F("def"));
  Transaction* txn = sdStorage.beginTxn(myIdx, F("abort.dat"));
  t->verify(txn, F("beginTxn failed"));
  t->verify(sdStorage.save(F("abort.dat"), &dto, txn), F("Save failed"));
  t->verify(sdStorage.idxUpsert(myIdx, &entry, txn), F("Index upsert failed"));

  t->verify(!cardExists("/TESTROOT/~IDX/idx9.idx"), F("Index file exists before commit"));
  t->verify(!cardExists("/TESTROOT/abort.dat"), F("File exists before commit"));
  t->verify(sdStorage.abortTxn(txn), F("abortTxn failed"));
  t->verify(!cardExists("/TESTROOT/~IDX/idx9.idx"), F("Aborted index created anyway"));
  t->verify(!cardExists("/TESTROOT/abort.dat"), F("Aborted file created anyway"));
}

// Records fname in the transaction's file on the card, as a transaction
// interrupted by a power loss would have
bool writeTxn(Transaction* txn, const char* fname) {
  char filename[64];
  helper.getTxnFilename(txn, filename, 64);
  char line[64];
  static const char fmt[] PROGMEM = "%s=%s\n";
  snprintf_P(line, 64, fmt, fname, helper.getTmpFilename(txn, fname));
  return cardWriteChecked(filename, line);
}

void testFsck(TestInvocation* t) {
  t->setName(F("Filesystem check and repair (fsck)"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  const char* fname1 = "/TESTROOT/fsck1.dat";
  const char* fname2 = "/TESTROOT/fsck2.dat";
  const char* fname3 = "/TESTROOT/~WORK/orphan.tmp";
  cardRemove(fname1);
  cardRemove(fname2);
  cardRemove(fname3);

  t->verify(cardDirEmpty("/TESTROOT/~WORK"), F("/TESTROOT/~WORK not empty!"));
  if (!t->passed()) return;

  // Create some files in the ~WORK dir simulating a power loss during
  // SD read/write activity. One uncommitted transaction, one that
  // has been marked ready to apply, and a file that isn't referenced
  // in any transaction
  Transaction* uncommitted = helper.newTransaction(&sdStorage);
  helper.addToTxn(uncommitted, fname1);
  t->verify(writeTxn(uncommitted, fname1), F("writeTxn failed for fname1"));
  if (!t->passed()) return;
  char* tmpFilename1 = helper.getTmpFilename(uncommitted, fname1);
  t->verify(cardWrite(tmpFilename1, "abc=123\n"), F("create fname1 tmpfile failed"));
  if (!t->passed()) return;
  t->verify(!cardExists(fname1), F("fname1 should NOT have been written"));
  if (!t->passed()) return;
  t->verify(cardExists(tmpFilename1), F("fname1 tmpfile should have been written"));
  if (!t->passed()) return;

  Transaction* committed = helper.newTransaction(&sdStorage);
  helper.commit(committed);
  helper.addToTxn(committed, fname2);
  t->verify(writeTxn(committed, fname2), F("writeTxn failed for fname2"));
  if (!t->passed()) return;
  char* tmpFilename2 = helper.getTmpFilename(committed, fname2);
  t->verify(cardWrite(tmpFilename2, "abc=123\n"), F("create fname2 tmpfile failed"));
  if (!t->passed()) return;
  t->verify(!cardExists(fname2), F("fname2 should NOT have been written"));
  if (!t->passed()) return;
  t->verify(cardExists(tmpFilename2), F("fname2 tmpfile should have been written"));
  if (!t->passed()) return;

  t->verify(cardWrite(fname3, "abc=123\n"), F("create fname3 failed"));
  if (!t->passed()) return;
  errThrown = false;
  delete uncommitted;
  delete committed;

  // Perform the fsck
  t->verify((helper.doFsck(&sdStorage) && !errThrown), F("fsck failed"));

  // uncommitted transaction should have been cleaned up, file should have been written for committed
  // transaction, orphan file should have been cleaned up
  t->verify(!cardExists(fname1), F("fname1 should NOT have been written"));
  t->verify(cardExists(fname2), F("fname2 should have been written"));
  t->verify(cardDirEmpty("/TESTROOT/~WORK"), F("/TESTROOT/~WORK not empty after fsck"));

  // cleanup
  cardRemove(fname2);
}

const char LOST_DIR[] = "/TESTROOT/~LOST";
const char WORK_DIR[] = "/TESTROOT/~WORK";

// True if removing path frees exactly one cluster, so path still owned
// its chain: false if a recovery freed it, letting a later write take it.
bool removeFreesOneCluster(const char* path) {
  uint32_t before;
  uint32_t after;
  bool freed = cardFreeClusters(&before) && cardRemove(path) && cardFreeClusters(&after);
  return freed && after == before + 1;
}

// Records each of fnames in the transaction's file on the card, as
// writeTxn() does for one.
bool writeTxnFiles(Transaction* txn, const char* fname1, const char* fname2) {
  char filename[64];
  helper.getTxnFilename(txn, filename, 64);
  char line[64];
  static const char fmt[] PROGMEM = "%s=%s\n";
  bool written = checkedWriteBegin(filename);
  snprintf_P(line, 64, fmt, fname1, helper.getTmpFilename(txn, fname1));
  written = written && checkedWriteChunk(line);
  snprintf_P(line, 64, fmt, fname2, helper.getTmpFilename(txn, fname2));
  written = written && checkedWriteChunk(line);
  return checkedWriteEnd() && written;
}

bool recoveryIs(SDStorage::RecoveryResult expected) {
  return sdStorage.getRecoveryResult() == expected;
}

void testFsck_tornSaveKeepsSavedFile(TestInvocation* t) {
  t->setName(F("begin() finishes a save whose rename was cut short"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  const char* saved = "/TESTROOT/torn.dat";
  helper.removeTree(&sdStorage, LOST_DIR);
  t->verify(cardWrite(saved, "p=0\n"), F("writing torn.dat failed"));
  Transaction* txn = helper.newTransaction(&sdStorage);
  helper.addToTxn(txn, saved);
  helper.commit(txn);
  t->verify(writeTxn(txn, saved), F("writing the commit file failed"));
  char* tmp = helper.getTmpFilename(txn, saved);
  t->verify(cardWrite(tmp, "p=1\n"), F("writing the tmp file failed"));
  // The rename to torn.dat reached the card, but its removal of the tmp entry didn't
  t->verify(cardRemove(saved), F("removing torn.dat failed"));
  if (!t->passed()) return;
  t->verify(cardLink(tmp, saved), F("SKIPPED: needs cardLink()"));
  delete txn;
  if (!t->passed()) return;

  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  t->verify(recoveryIs(SDStorage::RecoveryResult::FINISHED_COMMITS), F("expected FINISHED_COMMITS"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK not empty after recovery"));
  char text[16];
  t->verify(cardRead(saved, text, sizeof(text)), F("reading torn.dat failed"));
  t->verifyEqual(text, F("p=1\n"), F("torn.dat lost its data"));
  t->verify(removeFreesOneCluster(saved), F("recovery freed torn.dat's chain"));
}

void testFsck_tornTxnToCommitRename(TestInvocation* t) {
  t->setName(F("begin() finishes a commit whose rename to the commit name was cut short"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  const char* saved = "/TESTROOT/tornc.dat";
  helper.removeTree(&sdStorage, LOST_DIR);
  cardRemove(saved);
  Transaction* txn = helper.newTransaction(&sdStorage);
  helper.addToTxn(txn, saved);
  t->verify(writeTxn(txn, saved), F("writing the .txn file failed"));
  char txnPath[64];
  helper.getTxnFilename(txn, txnPath, sizeof(txnPath));
  helper.commit(txn);
  char commitPath[64];
  helper.getTxnFilename(txn, commitPath, sizeof(commitPath));
  t->verify(cardWrite(helper.getTmpFilename(txn, saved), "c=1\n"), F("writing the tmp file failed"));
  if (!t->passed()) return;
  t->verify(cardLink(txnPath, commitPath), F("SKIPPED: needs cardLink()"));
  delete txn;
  if (!t->passed()) return;

  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  t->verify(recoveryIs(SDStorage::RecoveryResult::FINISHED_COMMITS), F("expected FINISHED_COMMITS"));
  t->verify(!cardExists(txnPath), F("the .txn file is still there"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK not empty after recovery"));
  char text[16];
  t->verify(cardRead(saved, text, sizeof(text)), F("reading tornc.dat failed"));
  t->verifyEqual(text, F("c=1\n"), F("tornc.dat is wrong"));
  t->verify(removeFreesOneCluster(saved), F("recovery freed tornc.dat's chain"));
}

void testFsck_tornWorkDirMove(TestInvocation* t) {
  t->setName(F("begin() finishes a move of ~WORK into ~LOST that was cut short"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  helper.removeTree(&sdStorage, LOST_DIR);
  t->verify(cardWrite("/TESTROOT/~WORK/keep.dat", "k=1\n"), F("writing keep.dat failed"));
  t->verify(cardMkdir(LOST_DIR), F("making ~LOST failed"));
  if (!t->passed()) return;
  t->verify(cardLink(WORK_DIR, "/TESTROOT/~LOST/1"), F("SKIPPED: needs cardLink()"));
  if (!t->passed()) return;

  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  t->verify(recoveryIs(SDStorage::RecoveryResult::MOVED_WORK_DIR), F("expected MOVED_WORK_DIR"));
  char text[16];
  t->verify(cardRead("/TESTROOT/~LOST/1/keep.dat", text, sizeof(text)), F("~LOST/1/keep.dat is gone"));
  t->verifyEqual(text, F("k=1\n"), F("~LOST/1/keep.dat is wrong"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK should exist and be empty"));
  helper.removeTree(&sdStorage, LOST_DIR);
}

void testFsck_uncleanableWorkDirMovesToLost(TestInvocation* t) {
  t->setName(F("begin() moves a ~WORK it can't clean up into ~LOST"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  helper.removeTree(&sdStorage, LOST_DIR);
  // A directory that isn't empty can't be removed
  t->verify(cardMkdir("/TESTROOT/~WORK/SUB"), F("making ~WORK/SUB failed"));
  t->verify(cardWrite("/TESTROOT/~WORK/SUB/X.DAT", "x=1\n"), F("writing X.DAT failed"));
  if (!t->passed()) return;

  errThrown = false;
  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verify(recoveryIs(SDStorage::RecoveryResult::MOVED_WORK_DIR), F("expected MOVED_WORK_DIR"));
  t->verify(cardExists("/TESTROOT/~LOST/1/SUB/X.DAT"), F("~LOST/1/SUB/X.DAT is missing"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK should exist and be empty"));
  helper.removeTree(&sdStorage, LOST_DIR);
}

void testFsck_unappliableEntryIsLost(TestInvocation* t) {
  t->setName(F("begin() makes a file it can't apply missing and applies the rest"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  // A directory that isn't empty can't be replaced
  const char* blocked = "/TESTROOT/blocked";
  const char* applied = "/TESTROOT/applied.dat";
  helper.removeTree(&sdStorage, LOST_DIR);
  helper.removeTree(&sdStorage, blocked);
  cardRemove(applied);
  t->verify(cardMkdir(blocked), F("making blocked failed"));
  t->verify(cardWrite("/TESTROOT/blocked/X.DAT", "x=1\n"), F("writing X.DAT failed"));
  Transaction* txn = helper.newTransaction(&sdStorage);
  helper.addToTxn(txn, blocked);
  helper.addToTxn(txn, applied);
  helper.commit(txn);
  t->verify(writeTxnFiles(txn, blocked, applied), F("writing the commit file failed"));
  t->verify(cardWrite(helper.getTmpFilename(txn, blocked), "b=1\n"), F("writing blocked's tmp failed"));
  t->verify(cardWrite(helper.getTmpFilename(txn, applied), "a=1\n"), F("writing applied's tmp failed"));
  delete txn;
  if (!t->passed()) return;

  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  t->verify(recoveryIs(SDStorage::RecoveryResult::LOST_FILES), F("expected LOST_FILES"));
  t->verify(!cardExists(blocked), F("blocked should be missing"));
  char text[16];
  t->verify(cardRead(applied, text, sizeof(text)), F("applied.dat is missing"));
  t->verifyEqual(text, F("a=1\n"), F("applied.dat is wrong"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK not empty after recovery"));
  cardRemove(applied);
}

void testFsck_damagedCommitFileMovesWorkDir(TestInvocation* t) {
  t->setName(F("begin() applies nothing from a damaged commit file and moves ~WORK into ~LOST"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  const char* named = "/TESTROOT/dmgc.dat";
  helper.removeTree(&sdStorage, LOST_DIR);
  t->verify(cardWrite(named, "d=0\n"), F("writing dmgc.dat failed"));
  Transaction* txn = helper.newTransaction(&sdStorage);
  helper.addToTxn(txn, named);
  helper.commit(txn);
  char commitPath[64];
  helper.getTxnFilename(txn, commitPath, sizeof(commitPath));
  char line[64];
  static const char fmt[] PROGMEM = "%s=%s\n";
  snprintf_P(line, sizeof(line), fmt, named, helper.getTmpFilename(txn, named));
  // The line intact and its trailer changed, as card damage after the commit
  // file was written leaves it: without the check, the commit would apply.
  uint32_t crc = FileChecksum::INITIAL;
  for (const char* p = line; *p; p++) {
    FileChecksum::update(&crc, (uint8_t)*p);
  }
  char trailer[FileChecksum::TRAILER_LENGTH + 1];
  FileChecksum::formatTrailer(crc, trailer);
  trailer[2] = trailer[2] == '0' ? '1' : '0';
  bool written = cardWriteBegin(commitPath);
  written = cardWriteChunk(line) && written;
  written = cardWriteChunk(trailer) && written;
  t->verify(cardWriteEnd() && written, F("writing the commit file failed"));
  t->verify(cardWrite(helper.getTmpFilename(txn, named), "d=1\n"), F("writing the tmp file failed"));
  delete txn;
  if (!t->passed()) return;

  t->verify(sdStorage.begin(), F("begin() (recovery) failed"));
  t->verify(recoveryIs(SDStorage::RecoveryResult::MOVED_WORK_DIR), F("expected MOVED_WORK_DIR"));
  char text[16];
  t->verify(cardRead(named, text, sizeof(text)), F("reading dmgc.dat failed"));
  t->verifyEqual(text, F("d=0\n"), F("dmgc.dat changed"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK should exist and be empty"));
  helper.removeTree(&sdStorage, LOST_DIR);
  cardRemove(named);
}

void testMoveToLost_onCard(TestInvocation* t) {
  t->setName(F("moveToLost() moves a damaged file into ~LOST, bytes and all"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  helper.removeTree(&sdStorage, LOST_DIR);
  t->verify(cardWrite("/TESTROOT/MVL.DAT", "abc=def\n#00000000\n"), F("couldn't write MVL.DAT"));
  if (!t->passed()) return;
  t->verify(sdStorage.moveToLost(F("MVL.DAT")), F("moveToLost failed"));
  t->verify(!cardExists("/TESTROOT/MVL.DAT"), F("the original is still there"));
  char text[24];
  t->verify(cardRead("/TESTROOT/~LOST/1/MVL.DAT", text, sizeof(text)), F("~LOST/1/MVL.DAT is missing"));
  t->verifyEqual(text, F("abc=def\n#00000000\n"), F("~LOST/1/MVL.DAT differs from the original"));
  helper.removeTree(&sdStorage, LOST_DIR);
}

void testMoveToLost_largeFileIsQuick(TestInvocation* t) {
  t->setName(F("moveToLost() copies a 1 KB file in well under a second"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  helper.removeTree(&sdStorage, LOST_DIR);
  // 16 lines of 64 bytes
  bool written = cardWriteBegin("/TESTROOT/BIG.DAT");
  for (uint8_t i = 0; written && i < 16; i++) {
    written = cardWriteChunk("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcde\n");
  }
  t->verify(cardWriteEnd() && written, F("couldn't write BIG.DAT"));
  if (!t->passed()) return;
  uint32_t started = millis();
  t->verify(sdStorage.moveToLost(F("BIG.DAT")), F("moveToLost failed"));
  uint32_t elapsed = millis() - started;
  t->verify(elapsed < 1000, F("moveToLost took a second or more"));
  t->verify(!cardExists("/TESTROOT/BIG.DAT") && cardExists("/TESTROOT/~LOST/1/BIG.DAT"),
      F("BIG.DAT should have moved into ~LOST"));
  helper.removeTree(&sdStorage, LOST_DIR);
}

// Gathers listDir()'s names as "NAME,", moving MVDIR/W2.DAT into ~LOST when
// it's listed.
bool gatherAndMoveW2(const char* name, bool isDir, void* context) {
  (void)isDir;
  char* names = static_cast<char*>(context);
  strncat(names, name, 63 - strlen(names));
  strncat(names, ",", 63 - strlen(names));
  return strcmp(name, "W2.DAT") != 0 || sdStorage.moveToLost(F("MVDIR/W2.DAT"));
}

void testListDir_moveToLostWhileListing(TestInvocation* t) {
  t->setName(F("listDir() goes on listing after its callback moves an entry into ~LOST"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  helper.removeTree(&sdStorage, LOST_DIR);
  helper.removeTree(&sdStorage, "/TESTROOT/MVDIR");
  sdStorage.mkdir(F("MVDIR"));
  StreamableDTO dto;
  dto.put(F("abc"), F("def"));
  t->verify(sdStorage.save(F("MVDIR/W1.DAT"), &dto) && sdStorage.save(F("MVDIR/W2.DAT"), &dto)
      && sdStorage.save(F("MVDIR/W3.DAT"), &dto) && sdStorage.save(F("MVDIR/W4.DAT"), &dto), F("saves failed"));
  if (!t->passed()) return;
  char names[64] = "";
  t->verify(sdStorage.listDir(F("MVDIR"), gatherAndMoveW2, names), F("listDir failed"));
  t->verify(strstr(names, "W1.DAT,") && strstr(names, "W3.DAT,") && strstr(names, "W4.DAT,"),
      F("expected W1, W3 and W4 to be listed"));
  t->verify(cardExists("/TESTROOT/~LOST/1/W2.DAT") && !cardExists("/TESTROOT/MVDIR/W2.DAT"),
      F("W2.DAT should have moved into ~LOST"));
  helper.removeTree(&sdStorage, "/TESTROOT/MVDIR");
  helper.removeTree(&sdStorage, LOST_DIR);
}

void testPurge_keepsLostDir(TestInvocation* t) {
  t->setName(F("purge() keeps ~LOST"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  helper.removeTree(&sdStorage, LOST_DIR);
  t->verify(cardMkdir(LOST_DIR) && cardMkdir("/TESTROOT/~LOST/1"), F("making ~LOST/1 failed"));
  t->verify(cardWrite("/TESTROOT/~LOST/1/Y.DAT", "y=1\n"), F("writing Y.DAT failed"));
  t->verify(cardWrite("/TESTROOT/gone.dat", "g=1\n"), F("writing gone.dat failed"));
  if (!t->passed()) return;
  t->verify(sdStorage.purge(), F("purge() failed"));
  t->verify(cardExists("/TESTROOT/~LOST/1/Y.DAT"), F("~LOST/1/Y.DAT is gone"));
  t->verify(!cardExists("/TESTROOT/gone.dat"), F("gone.dat should have been removed"));
  t->verify(cardDirEmpty(WORK_DIR), F("~WORK should exist and be empty"));
  helper.removeTree(&sdStorage, LOST_DIR);
}

// Whether a CID's last byte holds the CRC7 of the 15 before it, shifted
// left with the end bit set, as the card writes it.
bool cidCrc7Matches(const uint8_t* cid) {
  uint8_t crc = 0;
  for (uint8_t i = 0; i < SDStorage::CID_SIZE - 1; i++) {
    uint8_t b = cid[i];
    for (uint8_t bit = 0; bit < 8; bit++) {
      crc <<= 1;
      if ((b ^ crc) & 0x80) {
        crc ^= 0x09;  // x^7 + x^3 + 1
      }
      b <<= 1;
    }
  }
  return cid[SDStorage::CID_SIZE - 1] == (uint8_t)((crc << 1) | 1);
}

void testReadCardCid_sameTwice(TestInvocation* t) {
  t->setName(F("readCardCid() reads the same valid CID twice"));
  t->verify(beginSuccess, F("SKIPPED"));
  if (!t->passed()) return;
  uint8_t first[SDStorage::CID_SIZE] = {};
  uint8_t second[SDStorage::CID_SIZE] = {};
  t->verify(sdStorage.readCardCid(first), F("The first read failed"));
  t->verify(sdStorage.readCardCid(second), F("The second read failed"));
  t->verify(memcmp(first, second, SDStorage::CID_SIZE) == 0, F("The reads differ"));
  t->verify(cidCrc7Matches(first), F("The CID's CRC7 doesn't match"));
  // All 0xFF, what an undriven MISO line reads, has a matching CRC7.
  bool allFF = true;
  for (uint8_t i = 0; i < SDStorage::CID_SIZE; i++) {
    allFF = allFF && first[i] == 0xFF;
  }
  t->verify(!allFF, F("The CID is all 0xFF"));
}

#endif
