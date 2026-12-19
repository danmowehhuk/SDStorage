// test/test-suite-sim/SimTests.h
//
// The mock-storage tests, shared by the Arduino suite (test-suite-sim.ino)
// and the AVR suite (../test-suite-sim-avr/test-suite-sim-avr.cpp). Each
// builds with -D__SDSTORAGE_TEST and supplies its own tests[] list.
#ifndef _SimTests_h
#define _SimTests_h

#include <SDStorage.h>
#include <StreamableManager.h>
#include <TestTool.h>
#include <sdstorage/Strings.h>
#include "MockSdFat.h"
#include "SDStorageTestHelper.h"

SDStorageTestHelper helper;
StreamableManager _streams;
SDStorage* sdStorage = nullptr;
bool beginSuccess = false;

using namespace SDStorageStrings;
using sdstorage::FileStatus;

#ifdef NO_ARDUINO
using BareMetalHAL::delay;
#endif

bool errThrown = false;
void errFunction() {
  errThrown = true;
}

void before() {
  if (!sdStorage) {
    sdStorage = new SDStorage(12, reinterpret_cast<const FlashStr*>(_MOCK_TESTROOT), errFunction);
    MockSdFat::TestState ts;
    ts.onExistsReturn[0] = false; // root exists?
    ts.onExistsReturn[1] = false; // workdir exists?
    ts.onExistsReturn[2] = false; // idx dir exists?
    ts.onExistsReturn[3] = false; // seq dir exists?
    beginSuccess = sdStorage->begin(&ts);
  }
}

// A failed commit blocks transactions until begin() runs again, so each test
// ends with one, as a restart would.
void after() {
  MockSdFat::TestState ts;
  sdStorage->begin(&ts);
}

void testBegin(TestInvocation* t) {
  t->setName(F("SDStorage initialization"));
  t->verify(beginSuccess, F("begin() failed"));
  t->verifyEqual(helper.getRootDir(sdStorage), F("/TESTROOT"));
  t->verifyEqual(helper.getWorkDir(sdStorage), F("/TESTROOT/~WORK"));
  t->verifyEqual(helper.getIdxDir(sdStorage), F("/TESTROOT/~IDX"));
  t->verifyEqual(helper.getSeqDir(sdStorage), F("/TESTROOT/~SEQ"));
}

void testPurge(TestInvocation* t) {
  t->setName(F("purge() removes everything under the root, then recreates the working dirs"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("~WORK/\n~IDX/\n~SEQ/\nA.DAT\n");
  ts.onRemoveTreeReturn = true;
  ts.onRemoveReturn = true;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = false;
  t->verify(sdStorage->purge(&ts), F("purge failed"));
  t->verify(ts.removeTreeCallCount == 3, F("expected three directories removed"));
  t->verifyEqual(ts.removeTreeCaptor, F("/TESTROOT/~SEQ"));
  t->verifyEqual(ts.removeCaptor, F("/TESTROOT/A.DAT"));
  t->verifyEqual(ts.mkdirCaptor, F("/TESTROOT/~SEQ"));
}

void testPurge_removeFails(TestInvocation* t) {
  t->setName(F("purge() fails if something under the root can't be removed"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("~WORK/\n");
  ts.onRemoveTreeReturn = false;
  t->verify(!sdStorage->purge(&ts), F("purge should fail"));
  t->verify(ts.mkdirCaptor == nullptr, F("nothing should be recreated"));
}

void testPurge_keepsLostDir(TestInvocation* t) {
  t->setName(F("purge() keeps ~LOST"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("~WORK/\n~IDX/\n~LOST/\nA.DAT\n");
  ts.onRemoveTreeReturn = true;
  ts.onRemoveReturn = true;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = false;
  t->verify(sdStorage->purge(&ts), F("purge failed"));
  t->verify(ts.removeTreeCallCount == 2, F("expected only ~WORK and ~IDX removed"));
  t->verifyEqual(ts.removeTreeCaptor, F("/TESTROOT/~IDX"));
}

void testBegin_noRecoveryOnEmptyWorkDir(TestInvocation* t) {
  t->setName(F("begin() with an empty work dir recovers nothing"));
  t->verify(beginSuccess, F("begin() failed"));
  t->verify(sdStorage->getRecoveryResult() == SDStorage::RecoveryResult::NONE,
      F("expected RecoveryResult::NONE"));
}

void testGetLostDir(TestInvocation* t) {
  t->setName(F("The lost-and-found dir is under the root"));
  t->verifyEqual(helper.getLostDir(sdStorage), F("/TESTROOT/~LOST"));
}

void testConstructor(TestInvocation* t) {
  t->setName(F("Constructor/destructor memory leaks"));
  auto errFunc = []() {};
  SDStorage* s0 = new SDStorage(12, "TESTROOT", errFunc);
  delete s0;
  SDStorage* s1 = new SDStorage(12, F("TESTROOT"), errFunc);
  delete s1;
  SDStorage* s2 = new SDStorage(12, _MOCK_TESTROOT, true, errFunc);
  delete s2;
}

void testCanonicalFilename(TestInvocation* t) {
  t->setName(F("Filename resolution"));
  char resolvedName[64];
  t->verify(helper.canonicalFilename(sdStorage, helper.toFilename(F("foo")), resolvedName, 64), 
        F("canonicalFilename call 1 failed"));
  t->verifyEqual(resolvedName, F("/TESTROOT/foo"), F("Prepend root dir prefix failed"));
  t->verify(helper.canonicalFilename(sdStorage, helper.toFilename(F("/foo")), resolvedName, 64), 
        F("canonicalFilename call 2 failed"));
  t->verifyEqual(resolvedName, F("/TESTROOT/foo"), F("Ignore leading slash failed"));
  t->verify(helper.canonicalFilename(sdStorage, helper.toFilename(F("/TESTROOT/foo")), resolvedName, 64),
        F("canonicalFilename call 3 failed"));
  t->verifyEqual(resolvedName, F("/TESTROOT/foo"), F("Ignore already under rootDir"));
}

void testCanonicalFilename_rejectsTooLong(TestInvocation* t) {
  t->setName(F("canonicalFilename rejects a name too long once the root is added"));
  char resolvedName[64];
  // 59 characters, 69 with "/TESTROOT/"; cut to 63, it ends in a valid name.
  t->verify(!helper.canonicalFilename(sdStorage,
        helper.toFilename(F("dir1/dir2/dir3/dir4/dir5/dir6/dir7/dir8/dir9/dir10/abcdefgh")), resolvedName, 64),
        F("canonicalFilename should have rejected a name that doesn't fit"));
  t->verify(!helper.canonicalFilename(sdStorage,
        helper.toFilename(F("/dir1/dir2/dir3/dir4/dir5/dir6/dir7/dir8/dir9/dir10/abcdefg")), resolvedName, 64),
        F("canonicalFilename should have rejected a name with a leading slash that doesn't fit"));
}

void testCanonicalFilename_rejectsInvalidFAT16Name(TestInvocation* t) {
  t->setName(F("Filename resolution - rejects invalid FAT16 name early"));
  char resolvedName[64];
  // "???" is not a valid FAT16 filename - this must fail here, at name
  // resolution time, before any transaction/lock state or SD I/O exists.
  t->verify(!helper.canonicalFilename(sdStorage, helper.toFilename(F("???")), resolvedName, 64),
        F("canonicalFilename should have rejected an invalid FAT16 name"));
}

void testMakeDir(TestInvocation* t) {
  t->setName(F("mkdir prepends rootDir"));
  MockSdFat::TestState ts;
  t->verify(sdStorage->mkdir(F("foo"), &ts), F("mkdir call failed"));
  t->verifyEqual(ts.mkdirCaptor, F("/TESTROOT/foo"));
}

void testFileExists(TestInvocation* t) {
  t->setName(F("file exists mock"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false;
  ts.onExistsReturn[1] = true;
  ts.onExistsReturn[2] = false;
  t->verify(!sdStorage->exists(F("foo"), &ts), F("expected false"));
  t->verify(sdStorage->exists(F("foo"), &ts), F("expected true"));
  t->verify(!sdStorage->exists(F("foo"), &ts), F("expected false"));
}

void testIsValidFAT16Filename(TestInvocation* t) {
  t->setName(F("FAT16 filename validation"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("")), F("Empty filename"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("  ")), F("Filename only spaces"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("foo.bar.baz")), F("Multiple dots in filename"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("filenametoolong.txt")), F("Filename too long"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("foo.")), F("Zero-length filename extension"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("foo.text")), F("Filename extension too long"));
  t->verify(!helper.isValidFAT16Filename(sdStorage, F("f£o.txt")), F("Invalid filename character"));
  t->verify(helper.isValidFAT16Filename(sdStorage, F("foo.txt")), F("Should have been valid filename"));
  t->verify(helper.isValidFAT16Filename(sdStorage, F("foo")), F("No filename extension should be valid"));
}

void testUint64ToString(TestInvocation* t) {
  t->setName(F("uint64_t to decimal string"));
  char buf[21]; // max uint64_t digits (20) + null terminator
  t->verify(uint64ToString(0, buf, sizeof(buf)), F("Failed on 0"));
  t->verifyEqual(buf, F("0"));
  t->verify(uint64ToString(12345, buf, sizeof(buf)), F("Failed on 12345"));
  t->verifyEqual(buf, F("12345"));
  t->verify(uint64ToString(18446744073709551615ULL, buf, sizeof(buf)), F("Failed on UINT64_MAX"));
  t->verifyEqual(buf, F("18446744073709551615"));
  t->verify(!uint64ToString(12345, buf, 3), F("Should have failed - buffer too small"));
  t->verify(!uint64ToString(0, nullptr, sizeof(buf)), F("Should have failed - null output"));
}

void testStringToUint64(TestInvocation* t) {
  t->setName(F("decimal string to uint64_t"));
  t->verify(stringToUint64("0") == 0, F("Failed on \"0\""));
  t->verify(stringToUint64("12345") == 12345, F("Failed on \"12345\""));
  t->verify(stringToUint64("18446744073709551615") == 18446744073709551615ULL, F("Failed on max value"));
  t->verify(stringToUint64("123abc") == 123, F("Should stop at first non-digit"));
  t->verify(stringToUint64(nullptr) == 0, F("Should return 0 for nullptr"));
}

void testEndsWithIgnoreCase(TestInvocation* t) {
  t->setName(F("endsWithIgnoreCase() ignores ASCII case"));
  t->verify(endsWithIgnoreCase("52.cmt", ".cmt"), F("same case"));
  t->verify(endsWithIgnoreCase("52.CMT", ".cmt"), F("upper-case string"));
  t->verify(endsWithIgnoreCase("52.cmt", ".CMT"), F("upper-case suffix"));
  t->verify(endsWithIgnoreCase("52.CmT", ".cMt"), F("mixed case"));
  t->verify(endsWithIgnoreCase("abc", ""), F("empty suffix"));
  t->verify(!endsWithIgnoreCase("52.txn", ".cmt"), F("different suffix"));
  t->verify(!endsWithIgnoreCase("cmt", ".cmt"), F("suffix longer than string"));
  t->verify(!endsWithIgnoreCase("52.cmt.x", ".cmt"), F("suffix not at the end"));
  t->verify(!endsWithIgnoreCase(nullptr, ".cmt"), F("null string"));
  t->verify(!endsWithIgnoreCase("52.cmt", nullptr), F("null suffix"));
  t->verify(!endsWithIgnoreCase("a@", "a`"), F("'@' and '`' differ by the case bit but are not letters"));
}

void testTransaction_fromCommitFileNameIsCommitted(TestInvocation* t) {
  t->setName(F("Transaction from a commit file name is committed whatever the case"));
  // fsck() builds a Transaction from each file it lists, and that decides
  // whether the transaction is applied or rolled back. FatFs lists 8.3 names
  // upper-case. The mock can't list a directory, so this checks that step.
  Transaction* lower = helper.txnFromFile(sdStorage, "/TESTROOT/~WORK/52.cmt");
  Transaction* upper = helper.txnFromFile(sdStorage, "/TESTROOT/~WORK/52.CMT");
  Transaction* notCommit = helper.txnFromFile(sdStorage, "/TESTROOT/~WORK/52.TXN");
  t->verify(helper.isCommitted(lower), F("52.cmt should be committed"));
  t->verify(helper.isCommitted(upper), F("52.CMT should be committed"));
  t->verify(!helper.isCommitted(notCommit), F("52.TXN should not be committed"));
  delete lower;
  delete upper;
  delete notCommit;
}

void testGetPathFromFilename(TestInvocation* t) {
  t->setName(F("Extract path from filename"));
  char path[64];
  t->verify(!helper.getPathFromFilename(sdStorage, F(""), path, 64), 
        F("should have failed (empty)"));
  t->verify(!helper.getPathFromFilename(sdStorage, F("  "), path, 64),
        F("should have failed (whitespace)"));
  t->verify(!helper.getPathFromFilename(sdStorage, F("bar"), path, 64),
        F("should have failed (no slash)"));
  t->verify(helper.getPathFromFilename(sdStorage, F("/bar"), path, 64),
        F("getPathFromFilename call 1 failed"));
  t->verifyEqual(path, F("/"));
  t->verify(helper.getPathFromFilename(sdStorage, F("foo/bar"), path, 64),
        F("getPathFromFilename call 2 failed"));
  t->verifyEqual(path, F("foo"));
  t->verify(helper.getPathFromFilename(sdStorage, F("/foo/bar"), path, 64),
        F("getPathFromFilename call 3 failed"));
  t->verifyEqual(path, F("/foo"));
  t->verify(helper.getPathFromFilename(sdStorage, F("/foo/bar/baz.txt"), path, 64),
        F("getPathFromFilename call 4 failed"));
  t->verifyEqual(path, F("/foo/bar"));
}

void testGetFilenameFromFullName(TestInvocation* t) {
  t->setName(F("Extract short file name from filename"));
  char filename[64];
  t->verify(!helper.getFilenameFromFullName(sdStorage, F(""), filename, 64), 
        F("should have failed (empty)"));
  t->verify(!helper.getFilenameFromFullName(sdStorage, F("  "), filename, 64), 
        F("should have failed (whitespace)"));
  t->verify(helper.getFilenameFromFullName(sdStorage, F("bar"), filename, 64), 
        F("getFilenameFromFullName call 1 failed"));
  t->verifyEqual(filename, F("bar"));
  t->verify(helper.getFilenameFromFullName(sdStorage, F("/bar"), filename, 64), 
        F("getFilenameFromFullName call 2 failed"));
  t->verifyEqual(filename, F("bar"));
  t->verify(helper.getFilenameFromFullName(sdStorage, F("foo/bar"), filename, 64), 
        F("getFilenameFromFullName call 3 failed"));
  t->verifyEqual(filename, F("bar"));
  t->verify(helper.getFilenameFromFullName(sdStorage, F("/foo/bar"), filename, 64), 
        F("getFilenameFromFullName call 4 failed"));
  t->verifyEqual(filename, F("bar"));
  t->verify(helper.getFilenameFromFullName(sdStorage, F("/foo/bar/baz.txt"), filename, 64), 
        F("getFilenameFromFullName call 5 failed"));
  t->verifyEqual(filename, F("baz.txt"));
}

void testCreateTransaction_happyPath(TestInvocation* t) {
  t->setName(F("Initialize a transaction - happy path"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists (overwriting)
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet

  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (txn) delete txn;
}

void testCreateTransaction_newFileInvalidName(TestInvocation* t) {
  t->setName(F("Initialize a transaction - bad file name"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // new file

  Transaction* txn = sdStorage->beginTxn(&ts, F("???"));
  t->verify(!txn, F("beginTxn should have failed"));
  if (txn) delete txn;
}

void testCreateTransaction_newFileNoSuchDir(TestInvocation* t) {
  t->setName(F("Initialize a transaction - no such path"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // new file
  ts.onExistsReturn[1] = false; // path does not exist

  Transaction* txn = sdStorage->beginTxn(&ts, F("foo/file.dat"));
  t->verify(!txn, F("beginTxn should have failed"));
  if (txn) delete txn;
}

void testCreateTransaction_newFileInvalidPath(TestInvocation* t) {
  t->setName(F("Initialize a transaction - path not a dir"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // new file
  ts.onExistsReturn[1] = true; // path does not exist
  ts.onIsDirectoryReturn = false;

  Transaction* txn = sdStorage->beginTxn(&ts, F("foo/file.dat"));
  t->verify(!txn, F("beginTxn should have failed"));
  if (txn) delete txn;
}

void testCreateTransaction_existingTmpFile(TestInvocation* t) {
  t->setName(F("Initialize a transaction - existing tmp file"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists (overwriting)
  ts.onExistsReturn[1] = true; // file1's temp file already exists

  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(!txn, F("beginTxn should have failed"));
  if (txn) delete txn;
}

void testTransactionalEraseFile_happyPath(TestInvocation* t) {
  t->setName(F("Transactional erase file - happy path"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists for txn
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet
  ts.onExistsReturn[2] = true; // file1.dat exists for erase

  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));
  t->verify(contains(ts.writeTxnDataCaptor.get(), F("file1.dat")), F("expected file1.dat in pre-erase transaction"));
  t->verify(!contains(ts.writeTxnDataCaptor.get(), F("{TOMBSTONE}")), F("unexpected tombstone in transaction"));
  ts.writeTxnDataCaptor.reset();

  t->verify(sdStorage->erase(&ts, F("file1.dat"), txn), F("erase call failed"));
  t->verify(contains(ts.writeTxnDataCaptor.get(), F("file1.dat")), F("expected file1.dat in post-erase transaction"));
  t->verify(contains(ts.writeTxnDataCaptor.get(), F("{TOMBSTONE}")), F("missing tombstone in transaction"));
  if (txn) delete txn;
}

void testTransactionalEraseFile_notInTransaction(TestInvocation* t) {
  t->setName(F("Transactional erase file - not in transaction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists for txn
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet
  ts.onExistsReturn[2] = true; // file3.dat exists for erase

  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));
  t->verify(!sdStorage->erase(&ts, F("file3.dat"), txn), F("Should have failed as file not part of transaction"));
  if (txn) delete txn;
}

void testAbortTransaction_happyPath(TestInvocation* t) {
  t->setName(F("Abort transaction - happy path"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists (overwriting)
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet

  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));

  ts.onRemoveReturn = true;
  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testAbortTransaction_abortFails(TestInvocation* t) {
  t->setName(F("Abort transaction - cannot cleanup tmp file"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists (overwriting)
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet

  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // all tmp files exist
  ts.onRemoveReturn = false; // can't remove tmp file
  t->verify(!sdStorage->abortTxn(txn, &ts), F("abortTxn should have failed"));

}

void testCommitTransaction_happyPath(TestInvocation* t) {
  t->setName(F("Commit transaction - happy path"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // newFile.dat does not exist (new file)
  ts.onExistsReturn[1] = true; // /TESTROOT exists
  ts.onIsDirectoryReturn = true; // /TESTROOT is a directory
  ts.onExistsReturn[2] = false; // newFile's tmp file does not exist yet

  Transaction* txn = sdStorage->beginTxn(&ts, "newFile.dat");
  StreamableDTO newDto;
  t->verify(txn, F("beginTxn failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // all tmp files exist
  ts.onRenameReturn = true; // .txn file renamed to .cmt, tmpFile renamed to newFile.dat
  ts.onRemoveReturn = true; // .cmt file removed
  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
  t->verifyEqual(ts.renameNewCaptor, F("/TESTROOT/newFile.dat"), F("newFile.dat not written"));
  t->verify(contains(ts.removeCaptor, F(".cmt")), F(".cmt file should have been last to remove"));
}

void testCommitTransaction_failure(TestInvocation* t) {
  t->setName(F("Commit transaction - failure"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // newFile.dat does not exist (new file)
  ts.onExistsReturn[1] = true; // /TESTROOT exists
  ts.onExistsReturn[2] = false; // newFile's tmp file does not exist yet
  ts.onExistsReturn[3] = true; // newFile's tmp file does exist now
  ts.onExistsReturn[4] = true; // newFile.dat exists (to remove before replace)
  ts.onIsDirectoryReturn = true; // /TESTROOT is a directory

  Transaction* txn = sdStorage->beginTxn(&ts, "newFile.dat");
  StreamableDTO newDto;
  t->verify(txn, F("beginTxn failed"));

  ts.onRenameReturn = false; // cause a failure
  ts.onRemoveReturn = true; // .cmt file removed
  t->verify(!sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
  t->verify(errThrown, F("Expected errFunction to be invoked"));
}

void testLoadFile(TestInvocation* t) {
  t->setName(F("Load a mock file from a stream"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists?

  ts.onLoadData = helper.withTrailer(F("foo=bar\n"));
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::OK, F("Load failed"));
  t->verifyEqual(dto.get(F("foo")), F("bar"));
}

void testLoadFile_withTxn_readsStagedEdit(TestInvocation* t) {
  t->setName(F("Load with an open transaction reads this transaction's staged edit, not the original"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;  // myFile.dat exists (overwriting) - beginTxn
  ts.onExistsReturn[1] = false; // myFile's tmp file doesn't exist yet - beginTxn's guard

  Transaction* txn = sdStorage->beginTxn(&ts, F("myFile.dat"));
  t->verify(txn, F("beginTxn failed"));

  ts.onExistsReturn[2] = true; // getReadSource: staged tmp file exists (written earlier in this txn)
  ts.onExistsReturn[3] = true; // load's own exists() check on the resolved readSource (the tmp file)
  ts.onLoadData = helper.withTrailer(F("foo=bar\n"));
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts, txn) == FileStatus::OK, F("Load with txn failed"));
  t->verifyEqual(dto.get(F("foo")), F("bar"));
  t->verify(endsWith(ts.loadFilenameCaptor, F(".tmp")), F("Should have loaded from this transaction's staged tmp file, not the original"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testSaveFile_noTxn(TestInvocation* t) {
  t->setName(F("Save a file without a transaction"));
  MockSdFat::TestState ts;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onExistsReturn[0] = false; // /TESTROOT/writeMe.dat exists?
  ts.onExistsReturn[1] = true;  // /TESTROOT exists?
  ts.onIsDirectoryReturn = true; // /TESTROOT is a dir

  StreamableDTO dto;
  dto.put("def", "ghi");
  t->verify(sdStorage->save(&ts, F("writeMe.dat"), &dto), F("Save failed"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("def=ghi\n")), F("Unexpected data written"));
  t->verify(endsWith(ts.removeCaptor, F(".cmt")), F("Last file removed should have been .cmt file"));
}

void testSimpleRead(TestInvocation* t) {
  t->setName(F("Simple storage reads a whole file under the root"));
  MockSdFat::TestState ts;
  ts.onReadTextData = helper.withTrailer(F("ABCD1234"));
  char buffer[9];
  t->verify(sdStorage->getSimpleSDStorage()->read(F("simple.txt"), buffer, sizeof(buffer), &ts),
        F("Read failed"));
  t->verifyEqual(buffer, F("ABCD1234"), F("Unexpected text read"));
  t->verifyEqual(ts.readTextFilenameCaptor, F("/TESTROOT/simple.txt"), F("Unexpected file read"));
}

void testSimpleRead_missingFile(TestInvocation* t) {
  t->setName(F("Simple storage fails to read a missing file"));
  MockSdFat::TestState ts;
  char buffer[9] = "stale";
  t->verify(!sdStorage->getSimpleSDStorage()->read(F("simple.txt"), buffer, sizeof(buffer), &ts),
        F("Read of a missing file should fail"));
  t->verifyEqual(buffer, F(""), F("The buffer should be left empty"));
}

void testSimpleRead_doesntFit(TestInvocation* t) {
  t->setName(F("Simple storage fails to read a file too long for the buffer"));
  MockSdFat::TestState ts;
  ts.onReadTextData = helper.withTrailer(F("ABCD12345"));
  char buffer[9];
  t->verify(!sdStorage->getSimpleSDStorage()->read(F("simple.txt"), buffer, sizeof(buffer), &ts),
        F("Read of a file too long should fail"));
  t->verifyEqual(buffer, F(""), F("The buffer should be left empty"));
}

void testSimpleRead_emptyFile(TestInvocation* t) {
  t->setName(F("Simple storage reads an empty file as empty text"));
  MockSdFat::TestState ts;
  ts.onReadTextData = helper.withTrailer(F(""));
  char buffer[9] = "stale";
  t->verify(sdStorage->getSimpleSDStorage()->read(F("simple.txt"), buffer, sizeof(buffer), &ts),
        F("Read failed"));
  t->verifyEqual(buffer, F(""), F("Unexpected text read"));
}

void testSimpleRead_invalidName(TestInvocation* t) {
  t->setName(F("Simple storage rejects an invalid FAT16 name"));
  MockSdFat::TestState ts;
  ts.onReadTextData = helper.withTrailer(F("ABCD1234"));
  char buffer[9] = "stale";
  t->verify(!sdStorage->getSimpleSDStorage()->read(F("toolongname.txt"), buffer, sizeof(buffer), &ts),
        F("Read of an invalid name should fail"));
  t->verifyEqual(buffer, F(""), F("The buffer should be left empty"));
  t->verify(ts.readTextFilenameCaptor == nullptr, F("Nothing should have been read"));
}

// Whether text went to a transaction's tmp file, not to the file itself.
bool isTmpFile(const char* filename) {
  return contains(filename, F("/TESTROOT/~WORK/")) && endsWithIgnoreCase(filename, ".tmp");
}

void testSimpleWrite(TestInvocation* t) {
  t->setName(F("Simple storage writes text to a file under the root, through a transaction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // simple.txt doesn't exist yet
  ts.onExistsReturn[1] = true; // /TESTROOT exists
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // its tmp file doesn't exist yet
  ts.onExistsReturn[3] = true; // the tmp file, when the commit is applied
  ts.onExistsReturn[4] = false; // simple.txt, when the commit is applied
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->getSimpleSDStorage()->write("simple.txt", "ABCD1234", &ts), F("Write failed"));
  t->verify(helper.hasValidTrailer(ts.writeTextDataCaptor.get(), F("ABCD1234")), F("Unexpected text written"));
  t->verify(isTmpFile(ts.writeTextFilenameCaptor), F("The text should go to a tmp file"));
  t->verifyEqual(ts.renameNewCaptor, F("/TESTROOT/simple.txt"), F("The tmp file should become simple.txt"));
}

void testSimpleWrite_failedWriteAborts(TestInvocation* t) {
  t->setName(F("A simple write that fails leaves the file as it was"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // simple.txt exists
  ts.onExistsReturn[1] = false; // its tmp file doesn't exist yet
  ts.onExistsReturn[2] = true; // the tmp file, when the transaction is aborted
  ts.onWriteTextFails = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(!sdStorage->getSimpleSDStorage()->write("simple.txt", "ABCD1234", &ts), F("Write should fail"));
  t->verify(isTmpFile(ts.writeTextFilenameCaptor), F("The text should have gone to a tmp file"));
  t->verify(ts.renameCallCount == 0, F("simple.txt shouldn't have been replaced"));
  t->verify(ts.removeCallCount == 2, F("The tmp file and the transaction should have been removed"));
  t->verify(endsWithIgnoreCase(ts.removeCaptor, ".txn"), F("The transaction wasn't aborted"));
}

void testSimpleWrite_invalidName(TestInvocation* t) {
  t->setName(F("Simple storage won't write to an invalid FAT16 name"));
  MockSdFat::TestState ts;
  t->verify(!sdStorage->getSimpleSDStorage()->write(F("toolongname.txt"), "ABCD1234", &ts),
        F("Write to an invalid name should fail"));
  t->verify(ts.writeTextFilenameCaptor == nullptr, F("Nothing should have been written"));
}

void testSimpleWrite_directoryIsntReplaced(TestInvocation* t) {
  t->setName(F("A simple write to a directory's name fails and leaves the directory"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // dir1 exists
  ts.onExistsReturn[1] = false; // its tmp file doesn't exist yet
  ts.onExistsReturn[2] = true; // the tmp file, when a commit is applied
  ts.onExistsReturn[3] = true; // dir1, when a commit is applied
  ts.onIsDirectoryReturn = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(!sdStorage->getSimpleSDStorage()->write(F("dir1"), "ABCD1234", &ts), F("Write should fail"));
  t->verify(ts.writeTextFilenameCaptor == nullptr, F("Nothing should have been written"));
  t->verify(ts.removeCallCount == 0, F("Nothing should have been removed"));
}

void testSimpleWrite_makesDirs(TestInvocation* t) {
  t->setName(F("Simple storage makes the directories a write needs"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // dir1
  ts.onExistsReturn[1] = false; // dir1/dir2
  ts.onExistsReturn[2] = false; // simple.txt
  ts.onExistsReturn[3] = true; // dir1/dir2, now made
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[4] = false; // its tmp file doesn't exist yet
  ts.onExistsReturn[5] = true; // the tmp file, when the commit is applied
  ts.onExistsReturn[6] = false; // simple.txt, when the commit is applied
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->getSimpleSDStorage()->write(F("dir1/dir2/simple.txt"), "ABCD1234", &ts),
        F("Write failed"));
  t->verify(ts.mkdirCallCount == 2, F("Both directories should have been made"));
  t->verifyEqual(ts.mkdirCaptor, F("/TESTROOT/dir1/dir2"), F("Unexpected directory made last"));
  t->verifyEqual(ts.renameNewCaptor, F("/TESTROOT/dir1/dir2/simple.txt"), F("Unexpected file written"));
}

void testSimpleWrite_existingDirs(TestInvocation* t) {
  t->setName(F("Simple storage doesn't remake directories that exist"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // dir1
  ts.onExistsReturn[1] = true; // simple.txt
  ts.onExistsReturn[2] = false; // its tmp file doesn't exist yet
  ts.onExistsReturn[3] = true; // the tmp file, when the commit is applied
  ts.onExistsReturn[4] = true; // simple.txt, when the commit is applied
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->getSimpleSDStorage()->write(F("/TESTROOT/dir1/simple.txt"), "ABCD1234", &ts),
        F("Write failed"));
  t->verify(ts.mkdirCallCount == 0, F("No directory should have been made"));
  t->verifyEqual(ts.renameNewCaptor, F("/TESTROOT/dir1/simple.txt"), F("Unexpected file written"));
}

void testSimpleWrite_invalidDirName(TestInvocation* t) {
  t->setName(F("Simple storage won't make a directory with an invalid FAT16 name"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = false;
  t->verify(!sdStorage->getSimpleSDStorage()->write(F("dir1/toolongdir/simple.txt"), "ABCD1234", &ts),
        F("Write under an invalid directory name should fail"));
  t->verifyEqual(ts.mkdirCaptor, F("/TESTROOT/dir1"), F("Only the valid directory should have been made"));
  t->verify(ts.writeTextFilenameCaptor == nullptr, F("Nothing should have been written"));
}

void testIdxFilename(TestInvocation* t) {
  t->setName(F("Index filename"));
  char idxFilename[64];
  t->verify(helper.getIndexFilename(sdStorage, Index(F("foo")), idxFilename, 64),
        F("getIndexFilename returned false"));
  t->verifyEqual(idxFilename, F("/TESTROOT/~IDX/foo.idx"), F("Incorrect index filename"));
}

void testIdxFilename_rejectsInvalidFAT16Name(TestInvocation* t) {
  t->setName(F("Index filename - rejects invalid FAT16 name early"));
  char idxFilename[64];
  t->verify(!helper.getIndexFilename(sdStorage, Index(F("???")), idxFilename, 64),
        F("getIndexFilename should have rejected an invalid FAT16 name"));
}

void testSequenceFilename(TestInvocation* t) {
  t->setName(F("Sequence filename"));
  char seqFilename[64];
  t->verify(helper.getSequenceFilename(sdStorage, sdstorage::Sequence(F("foo")), seqFilename, 64),
        F("getSequenceFilename returned false"));
  t->verifyEqual(seqFilename, F("/TESTROOT/~SEQ/foo.seq"));
}

void testSequenceFilename_rejectsInvalidFAT16Name(TestInvocation* t) {
  t->setName(F("Sequence filename - rejects invalid FAT16 name early"));
  char seqFilename[64];
  t->verify(!helper.getSequenceFilename(sdStorage, sdstorage::Sequence(F("???")), seqFilename, 64),
        F("getSequenceFilename should have rejected an invalid FAT16 name"));
}

void testSeqCurrent_notYetCreated_callsErrFunction(TestInvocation* t) {
  t->setName(F("Sequence current() - reading before next()/init() calls errFunction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet

  errThrown = false;
  t->verify(sdStorage->seqCurrent(Sequence(F("mySeq")), &ts) == 0, F("Expected 0 - reading an uninitialized sequence is an error"));
  t->verify(errThrown, F("Expected errFunction to be invoked"));
}

void testSeqCurrent_existingValue(TestInvocation* t) {
  t->setName(F("Sequence current() - existing value"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // mySeq.seq exists
  ts.onLoadData = helper.withTrailer(F("v=42\n"));

  t->verify(sdStorage->seqCurrent(Sequence(F("mySeq")), &ts) == 42, F("Expected 42"));
}

void testSeqInit_happyPath(TestInvocation* t) {
  t->setName(F("Sequence init() - sets an explicit starting value"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet (beginTxn's addFileToTxn, check 1)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~SEQ dir exists (addFileToTxn, check 2)
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // mySeq's tmp file doesn't exist yet (addFileToTxn, check 3)
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;

  t->verify(sdStorage->seqInit(&ts, Sequence(F("mySeq")), 1000), F("seqInit failed"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("v=1000\n")), F("Unexpected data written"));
}

void testSeqInit_rejectsZero(TestInvocation* t) {
  t->setName(F("Sequence init() - rejects an initial value of 0"));
  MockSdFat::TestState ts;

  errThrown = false;
  t->verify(!sdStorage->seqInit(&ts, Sequence(F("mySeq")), 0), F("seqInit should have failed for initialValue=0"));
  t->verify(errThrown, F("Expected errFunction to be invoked"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything"));
}

void testSeqNext_firstValueNoTxn(TestInvocation* t) {
  t->setName(F("Sequence next() - first value, implicit txn"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet (current() load)
  ts.onExistsReturn[1] = false; // mySeq.seq doesn't exist yet (beginTxn's addFileToTxn)
  ts.onExistsReturn[2] = true;  // /TESTROOT/~SEQ dir exists
  ts.onIsDirectoryReturn = true; // /TESTROOT/~SEQ is a directory
  ts.onExistsReturn[3] = false; // mySeq's tmp file doesn't exist yet
  ts.onRenameReturn = true; // commit txn
  ts.onRemoveReturn = true; // transaction cleanup

  uint64_t result = sdStorage->seqNext(&ts, Sequence(F("mySeq")));
  t->verify(result == 1, F("Expected 1 for a brand-new sequence's first next()"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("v=1\n")), F("Unexpected data written"));
  t->verify(endsWith(ts.removeCaptor, F(".cmt")), F("Last file removed should have been .cmt file"));
}

void testSeqNext_incrementsExistingValue(TestInvocation* t) {
  t->setName(F("Sequence next() - increments an existing value"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // mySeq.seq exists (current() load)
  ts.onLoadData = helper.withTrailer(F("v=41\n"));
  ts.onExistsReturn[1] = true; // mySeq.seq exists (beginTxn's addFileToTxn)
  ts.onExistsReturn[2] = false; // mySeq's tmp file doesn't exist yet
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;

  uint64_t result = sdStorage->seqNext(&ts, Sequence(F("mySeq")));
  t->verify(result == 42, F("Expected 42"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("v=42\n")), F("Unexpected data written"));
}

void testSeqNext_overflowCallsErrFunction(TestInvocation* t) {
  t->setName(F("Sequence next() - overflow calls errFunction, does not write"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // mySeq.seq exists (current() load)
  ts.onLoadData = helper.withTrailer(F("v=18446744073709551615\n")); // UINT64_MAX

  errThrown = false;
  uint64_t result = sdStorage->seqNext(&ts, Sequence(F("mySeq")));
  t->verify(result == 0, F("Expected 0 on overflow"));
  t->verify(errThrown, F("Expected errFunction to be invoked"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything"));
}

bool toDecimalString(uint64_t value, char* out) {
  return uint64ToString(value, out, 21); // 20 digits + null terminator
}

void testSeqNext_corruptZeroValueFails(TestInvocation* t) {
  t->setName(F("Sequence next() - existing file with unparseable/zero value fails, does not reset"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // mySeq.seq exists (current() load)
  ts.onLoadData = helper.withTrailer(F("garbage\n")); // no "v=" key parses to value 0
  ts.onExistsReturn[1] = true; // mySeq.seq still exists (next()'s curr==0 anomaly check)

  errThrown = false;
  uint64_t result = sdStorage->seqNext(&ts, Sequence(F("mySeq")));
  t->verify(result == 0, F("Expected 0 on corrupt/unparseable existing file"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything"));
}

void testSeqCurrent_stringify(TestInvocation* t) {
  t->setName(F("Sequence current() - stringify overload"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=42\n"));

  char out[21];
  t->verify(sdStorage->seqCurrent(Sequence(F("mySeq")), out, toDecimalString, &ts), F("seqCurrent stringify failed"));
  t->verifyEqual(out, F("42"));
}

void testSeqNext_stringify(TestInvocation* t) {
  t->setName(F("Sequence next() - stringify overload"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false;
  ts.onExistsReturn[1] = false;
  ts.onExistsReturn[2] = true;
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[3] = false;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;

  char out[21];
  t->verify(sdStorage->seqNext(&ts, Sequence(F("mySeq")), out, toDecimalString), F("seqNext stringify failed"));
  t->verifyEqual(out, F("1"));
}

void testSeqNext_stringify_overflowFails(TestInvocation* t) {
  t->setName(F("Sequence next() - stringify overload returns false on overflow"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=18446744073709551615\n"));

  char out[21];
  t->verify(!sdStorage->seqNext(&ts, Sequence(F("mySeq")), out, toDecimalString), F("Should have failed on overflow"));
}

void testSeqPeekNext_newSequence(TestInvocation* t) {
  t->setName(F("Sequence peekNext() - a brand-new sequence peeks 1, writes nothing"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet

  errThrown = false;
  t->verify(sdStorage->seqPeekNext(Sequence(F("mySeq")), &ts) == 1, F("Expected 1"));
  t->verify(!errThrown, F("errFunction should not be invoked"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything"));
}

void testSeqPeekNext_existingValue(TestInvocation* t) {
  t->setName(F("Sequence peekNext() - an existing value peeks one more, writes nothing"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // mySeq.seq exists
  ts.onLoadData = helper.withTrailer(F("v=41\n"));

  t->verify(sdStorage->seqPeekNext(Sequence(F("mySeq")), &ts) == 42, F("Expected 42"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything"));
}

void testSeqPeekNext_overflowCallsErrFunction(TestInvocation* t) {
  t->setName(F("Sequence peekNext() - overflow calls errFunction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=18446744073709551615\n")); // UINT64_MAX

  errThrown = false;
  t->verify(sdStorage->seqPeekNext(Sequence(F("mySeq")), &ts) == 0, F("Expected 0 on overflow"));
  t->verify(errThrown, F("Expected errFunction to be invoked"));
}

void testSeqPeekNext_corruptValueFails(TestInvocation* t) {
  t->setName(F("Sequence peekNext() - an unparseable existing file fails"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("garbage\n"));

  errThrown = false;
  t->verify(sdStorage->seqPeekNext(Sequence(F("mySeq")), &ts) == 0, F("Expected 0 on a corrupt file"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
}

void testSeqPeekNext_stringify(TestInvocation* t) {
  t->setName(F("Sequence peekNext() - stringify overload"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=41\n"));

  char out[21];
  t->verify(sdStorage->seqPeekNext(Sequence(F("mySeq")), out, toDecimalString, &ts), F("seqPeekNext stringify failed"));
  t->verifyEqual(out, F("42"));
}

void testBeginTxn_withSequence(TestInvocation* t) {
  t->setName(F("beginTxn() accepts a Sequence"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet
  ts.onExistsReturn[1] = true;  // /TESTROOT/~SEQ dir exists
  ts.onIsDirectoryReturn = true;

  Transaction* txn = sdStorage->beginTxn(&ts, Sequence(F("mySeq")));
  t->verify(txn, F("beginTxn failed"));
  if (txn) delete txn;
}

void testSeqNext_withExplicitTxn(TestInvocation* t) {
  t->setName(F("Sequence next() - explicit transaction, not auto-committed"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet (beginTxn's addFileToTxn)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~SEQ dir exists
  ts.onIsDirectoryReturn = true;

  Sequence mySeq(F("mySeq"));
  Transaction* txn = sdStorage->beginTxn(&ts, mySeq);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  // With an explicit txn, next() skips its own beginTxn/addFileToTxn call, so the
  // only remaining exists() call is current()'s single check (index 3, after the
  // 3 already consumed above by beginTxn); it defaults to false (mySeq.seq still
  // not found), which is exactly what's needed here.

  uint64_t result = sdStorage->seqNext(&ts, mySeq, txn);
  t->verify(result == 1, F("Expected 1"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("v=1\n")), F("Unexpected data written"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
}

void testSeqNext_withExplicitTxn_calledTwice(TestInvocation* t) {
  t->setName(F("Sequence next() - two calls on the same explicit txn return different values"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet (beginTxn's addFileToTxn, check 1)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~SEQ dir exists (addFileToTxn, check 2)
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // mySeq's tmp file doesn't exist yet (addFileToTxn, check 3)

  Sequence mySeq(F("mySeq"));
  Transaction* txn = sdStorage->beginTxn(&ts, mySeq);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  // First next() call: no pending tmp value written yet, so it falls back to
  // current(): index 3 = the pending-tmp-file exists check (false, nothing
  // written yet), index 4 = current()'s own exists check on mySeq.seq (false),
  // index 5 = the curr==0 anomaly check's exists on mySeq.seq (false, the
  // file genuinely doesn't exist yet).
  ts.onExistsReturn[3] = false;
  ts.onExistsReturn[4] = false;
  ts.onExistsReturn[5] = false;
  uint64_t first = sdStorage->seqNext(&ts, mySeq, txn);
  t->verify(first == 1, F("Expected 1 on first call"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("v=1\n")), F("Unexpected data written on first call"));

  // Second next() call: the pending tmp file now exists, holding the value
  // written by the first call - next() must read that instead of the
  // (still-uncommitted) committed file, or it would silently return 1 again.
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onLoadData = strdup(ts.writeDataCaptor.get()); // "v=1\n" - what the first call wrote
  ts.writeDataCaptor.reset();
  uint64_t second = sdStorage->seqNext(&ts, mySeq, txn);
  t->verify(second == 2, F("Expected 2 on second call - must not repeat 1"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("v=2\n")), F("Unexpected data written on second call"));

  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
}

void testSeqNext_explicitTxn_pendingValueLoadFailureFails(TestInvocation* t) {
  t->setName(F("Sequence next() - explicit txn pending value load failure fails, does not reset"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // mySeq.seq doesn't exist yet (beginTxn's addFileToTxn, check 1)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~SEQ dir exists (addFileToTxn, check 2)
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // mySeq's tmp file doesn't exist yet (addFileToTxn, check 3)

  Sequence mySeq(F("mySeq"));
  Transaction* txn = sdStorage->beginTxn(&ts, mySeq);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;

  // First call succeeds normally, writing "v=1\n" to the pending tmp file.
  ts.onExistsReturn[3] = false;
  ts.onExistsReturn[4] = false;
  ts.onExistsReturn[5] = false;
  uint64_t first = sdStorage->seqNext(&ts, mySeq, txn);
  t->verify(first == 1, F("Expected 1 on first call"));

  // Second call: the pending tmp file exists, but its content is unparseable
  // garbage (simulating a corrupted/failed read of the txn's own file) - this
  // must NOT be treated as "no pending value yet", and must NOT fall through
  // to writing 1 again.
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onLoadData = helper.withTrailer(F("garbage\n"));
  ts.writeDataCaptor.reset();

  errThrown = false;
  uint64_t second = sdStorage->seqNext(&ts, mySeq, txn);
  t->verify(second == 0, F("Expected 0 - must not silently reset to 1"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything on the failed read"));
}

void testToIndexLine(TestInvocation* t) {
  t->setName(F("Convert IndexEntry to chars"));
  char line[64];
  IndexEntry e0(F("key"), F("value"));
  t->verify(helper.toIndexLine(&e0, line, 64), F("toIndexLine 1 failed"));
  t->verifyEqual(line, F("key=value"));
  IndexEntry e1(F("key"));
  t->verify(helper.toIndexLine(&e1, line, 64), F("toIndexLine 2 failed"));
  t->verifyEqual(line, F("key="));
  IndexEntry e2(F(""));
  t->verify(!helper.toIndexLine(&e2, line, 64), F("Should have failed"));
}

void testParseIndexEntry(TestInvocation *t) {
  t->setName(F("Convert line to IndexEntry"));
  IndexEntry entry1 = helper.parseIndexEntry(F(""));
  t->verifyEqual(entry1.key, F(""));
  t->verify(!entry1.value, F("Expected value to be nullptr"));

  IndexEntry entry2 = helper.parseIndexEntry(F("myKey"));
  t->verifyEqual(entry2.key, F("myKey"), F("Expected key = 'myKey'"));
  t->verify(!entry2.value, F("Expected value to be nullptr"));

  IndexEntry entry3 = helper.parseIndexEntry(F("myKey=myValue"));
  t->verifyEqual(entry3.key, F("myKey"));
  t->verifyEqual(entry3.value, F("myValue"));

  IndexEntry entry4 = helper.parseIndexEntry(F("  myKey  =   myValue  "));
  t->verifyEqual(entry4.key, F("myKey"), F("Expected trimmed key"));
  t->verifyEqual(entry4.value, F("myValue"), F("Expected trimmed value"));

  IndexEntry entry5 = helper.parseIndexEntry(F("  = value  "));
  t->verifyEqual(entry5.key, F(""), F("Expected empty key"));
  t->verifyEqual(entry5.value, F("value"), F("Expected value = 'value'"));
}

void testIdxUpsert_firstEntryNoTxn(TestInvocation *t) {
  t->setName(F("Index upsert - firstEntryImplicitTxn"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist yet (new index)
  ts.onExistsReturn[1] = true; // /TESTROOT/~IDX dir exists
  ts.onIsDirectoryReturn = true; // /TESTROOT/~IDX is a directory
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet
  ts.onRenameReturn = true; // commit txn
  ts.onRemoveReturn = true; // transaction cleanup

  IndexEntry entry(F("fan"), F("1"));
  t->verify(sdStorage->idxUpsert(&ts, Index(F("myIndex")), &entry), F("First entry insert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("fan=1\n")), F("Unexpected first index entry written"));
  t->verify(endsWith(ts.removeCaptor, F(".cmt")), F("Last file removed should have been .cmt file"));
}

void testIdxUpsert_firstEntryWithTxn(TestInvocation *t) {
  t->setName(F("Index upsert - firstEntryWithTxn"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist yet (new index)
  ts.onExistsReturn[1] = true; // /TESTROOT/~IDX dir exists
  ts.onIsDirectoryReturn = true; // /TESTROOT/~IDX is a directory
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet (beginTxn's guard)

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[3] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[4] = false; // idxUpsert: readSource (original) doesn't exist -> first write
  IndexEntry entry(F("fan"), F("1"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry, txn), F("First entry insert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("fan=1\n")), F("Unexpected first index entry written"));

  ts.onExistsAlways = true; // simplify rest of the test
  ts.onExistsAlwaysReturn = true; // all tmp files exist
  ts.onRenameReturn = true; // commit txn
  ts.onRemoveReturn = true; // transaction cleanup

  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
  t->verify(endsWith(ts.removeCaptor, F(".cmt")), F("Last file removed should have been .cmt file"));
}

void testIdxUpsert_firstLine(TestInvocation* t) {
  t->setName(F("Index upsert - first line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("fan=1\n"));
  IndexEntry entry1(F("ear"), F("6"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Insert first line failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=1\n")), F("Inserted first line in wrong position"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_betweenLines(TestInvocation* t) {
  t->setName(F("Index upsert - between lines"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  IndexEntry entry1(F("egg"), F("12"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Insert between lines failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\negg=12\nfan=1\n")), F("Inserted between in wrong position"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_lastLine(TestInvocation* t) {
  t->setName(F("Index upsert - last line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  IndexEntry entry1(F("gum"), F("3"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Insert last line failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=1\ngum=3\n")), F("Inserted after last in wrong position"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_updateLine(TestInvocation* t) {
  t->setName(F("Index upsert - update line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  IndexEntry entry1(F("fan"), F("3"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Update index entry failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=3\n")), F("Unexpected index data after update entry"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_repeatedInSameTxn(TestInvocation *t) {
  t->setName(F("Index upsert - repeated in same transaction must not lose or duplicate the earlier upsert"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist yet (new index)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~IDX dir exists
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet (beginTxn's guard)

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[3] = false; // getReadSource (1st upsert): tmp doesn't exist -> readSource = original
  ts.onExistsReturn[4] = false; // idxUpsert (1st upsert): readSource doesn't exist -> first-write path
  IndexEntry entry1(F("fan"), F("1"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("First upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("fan=1\n")), F("Unexpected content after first upsert"));
  ts.writeIdxDataCaptor.reset();

  ts.onExistsReturn[5] = true; // getReadSource (2nd upsert): tmp now holds the 1st upsert -> readSource = tmp
  ts.onExistsReturn[6] = true; // idxUpsert (2nd upsert): readSource (tmp) exists -> stage+swap path
  ts.onExistsReturn[7] = true; // _swapIntoPlace: prior tmp exists -> remove it before renaming scratch into place
  ts.onRemoveReturn = true;
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("fan=1\n")); // what the staged tmp file (now readSource) actually holds
  IndexEntry entry2(F("ear"), F("6"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry2, txn), F("Second upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=1\n")), F("Second upsert lost or duplicated the first entry"));
  t->verify(endsWith(ts.readIdxFilenameCaptor, F(".tmp")), F("Second upsert should have read this transaction's own staged tmp file, not the original"));
  t->verify(endsWith(ts.renameOldCaptor, F(".tm2")), F("Expected the scratch file to be renamed into place"));
  t->verify(endsWith(ts.renameNewCaptor, F(".tmp")), F("Expected the scratch file to replace the staged tmp file"));

  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_sameKeyTwiceBeforeIndexExists(TestInvocation *t) {
  t->setName(F("Index upsert - same key twice before the index exists must not produce a duplicate line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist yet (new index)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~IDX dir exists
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet (beginTxn's guard)

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[3] = false; // getReadSource (1st upsert): tmp doesn't exist -> readSource = original
  ts.onExistsReturn[4] = false; // idxUpsert (1st upsert): readSource doesn't exist -> first-write path
  IndexEntry entry1(F("fan"), F("1"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("First upsert failed"));
  ts.writeIdxDataCaptor.reset();

  ts.onExistsReturn[5] = true; // getReadSource (2nd upsert, same key): tmp now holds "fan=1" -> readSource = tmp
  ts.onExistsReturn[6] = true; // idxUpsert (2nd upsert): readSource (tmp) exists -> stage+swap path (runs the dedupe filter)
  ts.onExistsReturn[7] = true; // _swapIntoPlace: prior tmp exists -> remove before renaming scratch into place
  ts.onRemoveReturn = true;
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("fan=1\n"));
  IndexEntry entry2(F("fan"), F("2"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry2, txn), F("Second upsert (same key) failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("fan=2\n")), F("Upserting the same key twice before the index exists produced a duplicate line"));

  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_dropsDuplicateKey(TestInvocation* t) {
  t->setName(F("Index upsert - drops a repeated key"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=3\near=3\nfan=1\n"));
  IndexEntry entry1(F("gum"), F("2"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=3\nfan=1\ngum=2\n")), F("Repeated key not dropped"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_dropsDuplicateKeyAfterUpsert(TestInvocation* t) {
  t->setName(F("Index upsert - drops a repeated key after the upserted one, keeping the first value"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=3\nfan=1\nfan=2\n"));
  IndexEntry entry1(F("ear"), F("6"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=1\n")), F("Repeated key not dropped"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_updatesDuplicateKey(TestInvocation* t) {
  t->setName(F("Index upsert - updating a repeated key leaves one line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=3\near=4\nfan=1\n"));
  IndexEntry entry1(F("ear"), F("6"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=1\n")), F("Repeated key not dropped"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_stopsAtEmptyKey(TestInvocation* t) {
  t->setName(F("Index upsert - fails, keeping the index, at a line with no key"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // a swap would succeed, so only the stop can fail the upsert
  ts.onReadIdxData = helper.withTrailer(F("ear=3\n=x\nfan=1\n"));
  IndexEntry entry1(F("gum"), F("2"));
  t->verify(!sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("Upsert should have failed"));
  t->verify(!ts.renameOldCaptor, F("The incomplete copy replaced the index"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxRemove(TestInvocation *t) {
  t->setName(F("Index remove"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;  // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original index file
  ts.onExistsReturn[3] = true;  // idxRemove: readSource (original) exists -> proceed
  ts.onExistsReturn[4] = false; // _swapIntoPlace: no prior tmp to remove - this is the first write
  ts.onRenameReturn = true;     // scratch file renamed into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\n"));
  t->verify(sdStorage->idxRemove(&ts, myIdx, F("ear"), txn), F("Remove key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("egg=45\nfan=1\n")), F("Unexpected index data after remove key"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxRemove_duplicateKey(TestInvocation *t) {
  t->setName(F("Index remove - removes a repeated key"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;  // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original index file
  ts.onExistsReturn[3] = true;  // idxRemove: readSource (original) exists -> proceed
  ts.onExistsReturn[4] = false; // _swapIntoPlace: no prior tmp to remove - this is the first write
  ts.onRenameReturn = true;     // scratch file renamed into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=3\nfan=1\nfan=1\ngum=2\n"));
  t->verify(sdStorage->idxRemove(&ts, myIdx, F("fan"), txn), F("Remove key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=3\ngum=2\n")), F("Repeated key not removed"));

  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxRemove_keyAddedEarlierInSameTxn(TestInvocation *t) {
  t->setName(F("Index remove of a key upserted earlier in the same open transaction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist yet (new index)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~IDX dir exists
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet (beginTxn's guard)

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[3] = false; // getReadSource (upsert): tmp doesn't exist -> readSource = original
  ts.onExistsReturn[4] = false; // idxUpsert: readSource doesn't exist -> first-write path
  IndexEntry entry(F("ear"), F("3"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry, txn), F("Upsert failed"));
  ts.writeIdxDataCaptor.reset();

  ts.onExistsReturn[5] = true; // getReadSource (remove): tmp now holds the upsert -> readSource = tmp
  ts.onExistsReturn[6] = true; // idxRemove: readSource (tmp) exists -> proceed
  ts.onExistsReturn[7] = true; // _swapIntoPlace: prior tmp exists -> remove before renaming scratch into place
  ts.onRemoveReturn = true;
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=3\n")); // what the staged tmp file (now readSource) actually holds
  t->verify(sdStorage->idxRemove(&ts, myIdx, F("ear"), txn), F("Remove of the just-upserted key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("")), F("Key added earlier in this same transaction was not removed"));

  sdStorage->abortTxn(txn, &ts);
}

void testIdxRenameKey_happyPath(TestInvocation *t) {
  t->setName(F("Rename index key - happy path"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onExistsReturn[1] = false; // temp file does not exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // simplify the rest of the test
  ts.onRenameReturn = true; // idxRename's scratch-file swap now renames into place
  ts.onRemoveReturn = true; // ...and removes any previously-staged tmp file first
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\n"));
  t->verify(sdStorage->idxRename(&ts, myIdx, F("egg"), F("bag"), txn), F("Rename key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("bag=45\near=3\nfan=1\n")), F("Unexpected index data after rename key"));

  t->verify(txn, F("txn is null"));
  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testIdxRenameKey_toEarlierKey(TestInvocation *t) {
  t->setName(F("Rename index key - to a key two lines earlier"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onExistsReturn[1] = false; // temp file does not exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // simplify the rest of the test
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\n"));
  t->verify(sdStorage->idxRename(&ts, myIdx, F("fan"), F("bag"), txn), F("Rename key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("bag=1\near=3\negg=45\n")), F("Unexpected index data after rename key"));

  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testIdxRenameKey_duplicateKey(TestInvocation *t) {
  t->setName(F("Rename index key - renames a repeated key once, with the first value"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onExistsReturn[1] = false; // temp file does not exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // simplify the rest of the test
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=3\nfan=1\nfan=2\n"));
  t->verify(sdStorage->idxRename(&ts, myIdx, F("fan"), F("bag"), txn), F("Rename key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("bag=1\near=3\n")), F("Repeated key not dropped"));

  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testIdxRenameKey_toExistingLaterKey(TestInvocation *t) {
  t->setName(F("Rename index key - fails, keeping the index, if the new key exists after the old"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onExistsReturn[1] = false; // temp file does not exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // simplify the rest of the test
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\ngum=7\n"));
  t->verify(!sdStorage->idxRename(&ts, myIdx, F("ear"), F("fan"), txn), F("Rename key should have failed"));
  t->verify(!ts.renameOldCaptor, F("The incomplete copy replaced the index"));

  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testIdxRenameKey_toExistingEarlierKey(TestInvocation *t) {
  t->setName(F("Rename index key - fails, keeping the index, if the new key exists before the old"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onExistsReturn[1] = false; // temp file does not exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // simplify the rest of the test
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\ngum=7\n"));
  t->verify(!sdStorage->idxRename(&ts, myIdx, F("fan"), F("ear"), txn), F("Rename key should have failed"));
  t->verify(!ts.renameOldCaptor, F("The incomplete copy replaced the index"));

  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testIdxRenameKey_keyDoesntExist(TestInvocation *t) {
  delay(100);
  t->setName(F("Rename index key - key doesn't exist"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onExistsReturn[1] = false; // temp file does not exist yet

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // simplify the rest of the test
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\n"));
  t->verify(!sdStorage->idxRename(&ts, myIdx, F("foo"), F("bag"), txn), F("Rename key should have failed"));

  ts.onRemoveReturn = true;
  t->verify(txn, F("txn is null"));
  t->verify(sdStorage->abortTxn(txn, &ts), F("abortTxn failed"));
}

void testIdxRenameKey_addedEarlierInSameTxn(TestInvocation *t) {
  t->setName(F("Rename a key upserted earlier in the same open transaction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist yet (new index)
  ts.onExistsReturn[1] = true;  // /TESTROOT/~IDX dir exists
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet (beginTxn's guard)

  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));

  ts.onExistsReturn[3] = false; // getReadSource (upsert egg): tmp doesn't exist -> readSource = original
  ts.onExistsReturn[4] = false; // idxUpsert: readSource doesn't exist -> first-write path
  IndexEntry entry1(F("egg"), F("45"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry1, txn), F("First upsert failed"));
  ts.writeIdxDataCaptor.reset();

  ts.onExistsReturn[5] = true; // getReadSource (upsert fan): tmp holds "egg=45" -> readSource = tmp
  ts.onExistsReturn[6] = true; // idxUpsert: readSource (tmp) exists -> stage+swap path
  ts.onExistsReturn[7] = true; // _swapIntoPlace: prior tmp exists -> remove before renaming scratch into place
  ts.onRemoveReturn = true;
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("egg=45\n"));
  IndexEntry entry2(F("fan"), F("1"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry2, txn), F("Second upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("egg=45\nfan=1\n")), F("Unexpected content after second upsert"));
  ts.writeIdxDataCaptor.reset();

  ts.onExistsReturn[8] = true;  // getReadSource (rename): tmp holds "egg=45\nfan=1" -> readSource = tmp
  ts.onExistsReturn[9] = true;  // _idxScan's own exists() check on readSource (tmp)
  ts.onExistsReturn[10] = true; // _swapIntoPlace: prior tmp exists -> remove before renaming scratch into place
  ts.onReadIdxData = helper.withTrailer(F("egg=45\nfan=1\n"));
  t->verify(sdStorage->idxRename(&ts, myIdx, F("egg"), F("bag"), txn), F("Rename of the just-upserted key failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("bag=45\nfan=1\n")), F("Key added earlier in this transaction was not renamed correctly"));

  sdStorage->abortTxn(txn, &ts);
}

void testIdxLookup(TestInvocation *t) {
  t->setName(F("Index lookup"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("bar=\near=3\negg=45\nfan=1\n"));

  Index myIdx(F("myIndex"));
  char buffer[10] = { '\0' };
  t->verify(sdStorage->idxLookup(myIdx, F("egg"), buffer, 64, &ts), F("Scan failed"));
  t->verifyEqual(buffer, F("45"));
  char buffer1[10] = { '\0' };
  t->verify(!sdStorage->idxLookup(myIdx, F("foo"), buffer, 10, &ts), F("Expected failure"));
  char buffer2[10] = { '\0' };
  t->verify(sdStorage->idxLookup(myIdx, F("bar"), buffer, 10, &ts), F("Scan failed"));
  t->verify(isEmpty(buffer2), F("Expected empty buffer"));
}

void testIdxHasKey(TestInvocation *t) {
  t->setName(F("Index key exists"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;

  Index myIdx(F("myIndex"));
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nfan=1\n"));
  t->verify(sdStorage->idxHasKey(myIdx, F("ear"), &ts), F("Key should have existed"));
  t->verify(!sdStorage->idxHasKey(myIdx, F("lap"), &ts), F("Key should not have existed"));
}

// An index of the keys k00 to k99, in lines "kNN=N" (6 bytes each, 600 in all).
// It's larger than the part of an index a lookup scans line by line.
const uint8_t LARGE_INDEX_KEYS = 100;
const uint8_t LARGE_INDEX_LINE_LENGTH = 6;

// lastNewline false leaves the last line without its newline.
char* largeIndexData(bool lastNewline = true) {
  char* data = static_cast<char*>(malloc(LARGE_INDEX_KEYS * LARGE_INDEX_LINE_LENGTH + 1));
  for (uint8_t i = 0; i < LARGE_INDEX_KEYS; i++) {
    snprintf_P(data + i * LARGE_INDEX_LINE_LENGTH, LARGE_INDEX_LINE_LENGTH + 1, PSTR("k%02u=%u\n"), i, i % 10);
  }
  if (!lastNewline) {
    data[LARGE_INDEX_KEYS * LARGE_INDEX_LINE_LENGTH - 1] = '\0';
  }
  char* checked = helper.withTrailer(data);
  free(data);
  return checked;
}

void testIdxHasKey_largeIndex(TestInvocation *t) {
  t->setName(F("Index key exists, in a large index"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onReadIdxData = largeIndexData();

  Index myIdx(F("myIndex"));
  char key[5]; // Enough for "k99x" + null terminator
  bool everyKeyFound = true;
  bool noKeyBetweenFound = true;
  for (uint8_t i = 0; i < LARGE_INDEX_KEYS; i++) {
    snprintf_P(key, sizeof(key), PSTR("k%02u"), i);
    everyKeyFound &= sdStorage->idxHasKey(myIdx, key, &ts);
    snprintf_P(key, sizeof(key), PSTR("k%02ux"), i);
    noKeyBetweenFound &= !sdStorage->idxHasKey(myIdx, key, &ts);
  }
  t->verify(everyKeyFound, F("A key in the index wasn't found"));
  t->verify(noKeyBetweenFound, F("A key between two keys was found"));
  t->verify(!sdStorage->idxHasKey(myIdx, F("a"), &ts), F("A key before the first was found"));
}

void testIdxLookup_largeIndex(TestInvocation *t) {
  t->setName(F("Index lookup, in a large index"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onReadIdxData = largeIndexData();

  Index myIdx(F("myIndex"));
  char buffer[4] = { '\0' };
  t->verify(sdStorage->idxLookup(myIdx, F("k00"), buffer, sizeof(buffer), &ts), F("First key not found"));
  t->verifyEqual(buffer, F("0"), F("Wrong value for the first key"));
  t->verify(sdStorage->idxLookup(myIdx, F("k57"), buffer, sizeof(buffer), &ts), F("Middle key not found"));
  t->verifyEqual(buffer, F("7"), F("Wrong value for a middle key"));
  t->verify(sdStorage->idxLookup(myIdx, F("k99"), buffer, sizeof(buffer), &ts), F("Last key not found"));
  t->verifyEqual(buffer, F("9"), F("Wrong value for the last key"));
}

void testIdxHasKey_readsPartOfLargeIndex(TestInvocation *t) {
  t->setName(F("Index key exists, reading part of a large index"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onReadIdxData = largeIndexData();
  const uint16_t halfTheIndex = LARGE_INDEX_KEYS * LARGE_INDEX_LINE_LENGTH / 2;

  Index myIdx(F("myIndex"));
  t->verify(sdStorage->idxHasKey(myIdx, F("k99"), &ts), F("Last key not found"));
  t->verify(ts.idxBytesRead > 0, F("Nothing was read"));
  t->verify(ts.idxBytesRead < halfTheIndex, F("Read half the index or more to find its last key"));
  ts.idxBytesRead = 0;
  t->verify(!sdStorage->idxHasKey(myIdx, F("k50x"), &ts), F("Missing key was found"));
  t->verify(ts.idxBytesRead < halfTheIndex, F("Read half the index or more for a missing key"));
}

void testIdxHasKey_largeIndexWithoutLastNewline(TestInvocation *t) {
  t->setName(F("Index key exists, large index without a last newline"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onReadIdxData = largeIndexData(false);

  Index myIdx(F("myIndex"));
  t->verify(sdStorage->idxHasKey(myIdx, F("k99"), &ts), F("Last key not found"));
  t->verify(sdStorage->idxHasKey(myIdx, F("k98"), &ts), F("Second-last key not found"));
  t->verify(!sdStorage->idxHasKey(myIdx, F("k99x"), &ts), F("Key after the last was found"));
}

void testIdxSearchResults(TestInvocation *t) {
  t->setName(F("SearchResults struct"));
  sdstorage::SearchResults* sr = new sdstorage::SearchResults("a");
  t->verifyEqual(sr->searchPrefix, F("a"));
  delete sr;
}

void testIdxPrefixSearch_noResults(TestInvocation *t) {
  t->setName(F("Index prefix search with no results"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // index file exists

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("a");
  t->verify(sdStorage->idxPrefixSearch(myIdx, &sr, &ts), F("idxPrefixSearch failed"));
  t->verify(!sr.matchResult, F("Should have found no matches"));
  t->verify(!sr.trieResult, F("Trie results should be empty"));
  t->verify(!sr.trieMode, F("Should not have switched to trie mode"));
}

void testIdxPrefixSearch_emptySearchString(TestInvocation *t) {
  t->setName(F("Index prefix search with empty search string"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // index file exists
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nera=12\nerf=20\nfan=1\nglob=\n"));

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("");
  sdStorage->idxPrefixSearch(myIdx, &sr, &ts);
  t->verify(sr.matchResult, F("matchResult should be populated"));

  char* keys[] = { "ear", "egg", "era", "erf", "fan", "glob" };
  char* values[] = { "3", "45", "12", "20", "1", "" };
  sdstorage::KeyValue* kv = sr.matchResult;

  for (uint8_t i = 0; i < 6; i++) {
    t->verify(kv, F("Result should not be nullptr"));
    t->verifyEqual(kv->key, keys[i], F("Incorrect key result"));
    t->verifyEqual(kv->value, values[i], F("Incorrect value result"));
    kv = kv->next;
  }
  t->verify(!kv, F("Unexpected extra results"));
}

void testIdxPrefixSearch_under10Matches(TestInvocation *t) {
  t->setName(F("Index prefix search with <10 matches"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // index file exists
  ts.onReadIdxData = helper.withTrailer(F("ear=3\negg=45\nera=12\nerf=20\nfan=1\nglob=\n"));

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("e");
  t->verifyEqual(sr.searchPrefix, F("e"), F("Wrong search prefix passed"));
  sdStorage->idxPrefixSearch(myIdx, &sr, &ts);
  t->verifyEqual(sr.searchPrefix, F("e"), F("Search prefix changed!"));
  t->verify(sr.matchResult, F("matchResult should be populated"));
  t->verify(!sr.trieResult, F("trieResult should not be populated"));
  t->verify(!sr.trieMode, F("Should not have switched to trie mode"));

  char* keys[] = { "ear", "egg", "era", "erf" };
  char* values[] = { "3", "45", "12", "20" };
  sdstorage::KeyValue* kv = sr.matchResult;

  for (uint8_t i = 0; i < 4; i++) {
    t->verify(kv, F("Result should not be nullptr"));
    t->verifyEqual(kv->key, keys[i], F("Incorrect key result"));
    t->verifyEqual(kv->value, values[i], F("Incorrect value result"));
    kv = kv->next;
  }
  t->verify(!kv, F("Unexpected extra results"));
}

void testIdxPrefixSearch_over10Matches(TestInvocation *t) {
  t->setName(F("Index prefix search with >10 matches"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // index file exists
  ts.onReadIdxData = helper.withTrailer(F("are=1\near=3\neast=23\ned=209\negg=45\nent=65\nera=12\nerf=20\neta=2\netre=98\neva=4\nexit=4\nfan=1\nglob=\n"));

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("e");
  sdStorage->idxPrefixSearch(myIdx, &sr, &ts);
  t->verify(!sr.matchResult, F("matchResult should not be populated"));
  t->verify(sr.trieResult, F("trieResult should be populated"));
  t->verify(sr.trieMode, F("Should have switched to trie mode"));

  char* keys[] = { "a", "d", "g", "n", "r", "t", "v", "x" };
  char* values[] = { "", "209", "", "", "", "", "", "" };
  sdstorage::KeyValue* kv = sr.trieResult;

  for (uint8_t i = 0; i < 8; i++) {
    t->verify(kv, F("Result should not be nullptr"));
    t->verifyEqual(kv->key, keys[i], F("Incorrect key result"));
    t->verifyEqual(kv->value, values[i], F("Incorrect value result"));
    kv = kv->next;
  }
  t->verify(!kv, F("Unexpected extra results"));
}

void testIdxPrefixSearch_largeIndex(TestInvocation *t) {
  t->setName(F("Index prefix search, reading part of a large index"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // index file exists
  ts.onReadIdxData = largeIndexData();

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("k5");
  t->verify(sdStorage->idxPrefixSearch(myIdx, &sr, &ts), F("idxPrefixSearch failed"));
  t->verify(!sr.trieMode, F("Should not have switched to trie mode"));
  char key[4]; // Enough for "k59" + null terminator
  sdstorage::KeyValue* kv = sr.matchResult;
  for (uint8_t i = 50; i < 60; i++) {
    snprintf_P(key, sizeof(key), PSTR("k%02u"), i);
    t->verify(kv, F("Result should not be nullptr"));
    if (!t->passed()) return;
    t->verifyEqual(kv->key, key, F("Incorrect key result"));
    kv = kv->next;
  }
  t->verify(!kv, F("Unexpected extra results"));
  t->verify(ts.idxBytesRead > 0, F("Nothing was read"));
  t->verify(ts.idxBytesRead < LARGE_INDEX_KEYS * LARGE_INDEX_LINE_LENGTH / 2,
      F("Read half the index or more"));
}

void testIdxPrefixSearch_largeIndexEmptyPrefix(TestInvocation *t) {
  t->setName(F("Index prefix search, empty prefix on a large index"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // index file exists
  ts.onReadIdxData = largeIndexData();

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("");
  t->verify(sdStorage->idxPrefixSearch(myIdx, &sr, &ts), F("idxPrefixSearch failed"));
  t->verify(sr.trieMode, F("Should have switched to trie mode"));
  t->verify(sr.trieResult, F("trieResult should be populated"));
  if (!t->passed()) return;
  t->verifyEqual(sr.trieResult->key, F("k"), F("Every key starts with k"));
  t->verify(!sr.trieResult->next, F("Unexpected extra trie results"));
  t->verify(ts.idxBytesRead == LARGE_INDEX_KEYS * LARGE_INDEX_LINE_LENGTH, F("Should read every key"));
}

void testIdxPrefixSearch_largeIndexPrefixIsKey(TestInvocation *t) {
  t->setName(F("Index prefix search, prefix that is a key in a large index"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // index file exists
  ts.onReadIdxData = largeIndexData();

  Index myIdx(F("myIndex"));
  sdstorage::SearchResults sr("k50");
  t->verify(sdStorage->idxPrefixSearch(myIdx, &sr, &ts), F("idxPrefixSearch failed"));
  t->verify(sr.matchResult, F("matchResult should be populated"));
  if (!t->passed()) return;
  t->verifyEqual(sr.matchResult->key, F("k50"), F("Incorrect key result"));
  t->verifyEqual(sr.matchResult->value, F("0"), F("Incorrect value result"));
  t->verify(!sr.matchResult->next, F("Unexpected extra results"));
}

// Collects the names _listDir() reports, as "A|B|", stopping after maxNames.
struct ListCapture {
  char names[48] = "";
  uint8_t count = 0;
  uint8_t maxNames = 255;
};

bool captureName(const char* name, bool /*isDir*/, void* capture) {
  ListCapture* c = static_cast<ListCapture*>(capture);
  strcat(c->names, name);
  strcat(c->names, "|");
  c->count++;
  return c->count < c->maxNames;
}

void testListDir_callsForEachName(TestInvocation *t) {
  t->setName(F("_listDir() reports each name in order"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("A.TMP\nB.CMT\n");
  ListCapture capture;
  t->verify(helper.listDir(sdStorage, "/TESTROOT/~WORK", captureName, &capture, &ts), F("_listDir failed"));
  t->verifyEqual(capture.names, F("A.TMP|B.CMT|"));
}

void testListDir_stopsWhenFunctionReturnsFalse(TestInvocation *t) {
  t->setName(F("_listDir() stops when the function returns false"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("A.TMP\nB.CMT\n");
  ListCapture capture;
  capture.maxNames = 1;
  t->verify(helper.listDir(sdStorage, "/TESTROOT/~WORK", captureName, &capture, &ts), F("_listDir failed"));
  t->verifyEqual(capture.names, F("A.TMP|"));
}

// Begins a transaction on a new file, as testCommitTransaction_happyPath does.
Transaction* beginNewFileTxn(MockSdFat::TestState* ts) {
  ts->onExistsReturn[0] = false; // newFile.dat does not exist (new file)
  ts->onExistsReturn[1] = true; // /TESTROOT exists
  ts->onIsDirectoryReturn = true; // /TESTROOT is a directory
  ts->onExistsReturn[2] = false; // newFile's tmp file does not exist yet
  return sdStorage->beginTxn(ts, "newFile.dat");
}

void testApply_retriesAFailedRename(TestInvocation* t) {
  t->setName(F("Applying a commit retries a rename that fails once"));
  errThrown = false;
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRenameReturns[0] = true; // .txn to .cmt
  ts.onRenameReturns[1] = false; // tmp to newFile.dat, first try
  ts.renameReturnsCount = 2;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verifyEqual(ts.renameNewCaptor, F("/TESTROOT/newFile.dat"), F("newFile.dat not written"));
}

void testApply_sharedChainRemovesTmpEntryOnly(TestInvocation* t) {
  t->setName(F("Applying a commit whose rename already happened removes only the tmp entry"));
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onChainSharingReturn = sdstorage::ChainSharing::SHARED;
  ts.onRemoveEntryOnlyReturn = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
  t->verify(contains(ts.removeEntryOnlyCaptor, F("~WORK")), F("the tmp entry wasn't removed"));
  t->verify(contains(ts.renameNewCaptor, F(".cmt")), F("the tmp file shouldn't have been renamed"));
  t->verify(ts.removeCallCount == 1, F("only the .cmt file should have been removed"));
}

void testCommit_failureKeepsCommitFile(TestInvocation* t) {
  t->setName(F("A commit that fails part way keeps its commit file"));
  errThrown = false;
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRenameReturns[0] = true; // .txn to .cmt
  ts.renameReturnsCount = 1;
  ts.onRenameReturn = false; // tmp to newFile.dat never works
  ts.onRemoveReturn = true;
  t->verify(!sdStorage->commitTxn(txn, &ts), F("commitTxn should have failed"));
  t->verify(errThrown, F("Expected errFunction to be invoked"));
  t->verify(!contains(ts.removeCaptor, F(".cmt")), F("the .cmt file was removed"));
}

void testApply_loseUnappliableMakesFileMissing(TestInvocation* t) {
  t->setName(F("Applying with loseUnappliable makes a file that can't be applied missing"));
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRenameReturn = false;
  ts.onRemoveReturn = true;
  t->verify(helper.applyChanges(sdStorage, txn, true, &ts), F("applyChanges failed"));
  t->verify(helper.didLoseFiles(sdStorage), F("didLoseFiles() should be true"));
  t->verifyEqual(ts.removeCaptor, F("/TESTROOT/newFile.dat"), F("newFile.dat wasn't removed"));
  delete txn;
}

void testApply_tombstoneRemoveIsRetried(TestInvocation* t) {
  t->setName(F("Applying a commit retries a delete that fails once"));
  errThrown = false;
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists for txn
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet
  ts.onExistsReturn[2] = true; // file1.dat exists for erase
  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  t->verify(sdStorage->erase(&ts, F("file1.dat"), txn), F("erase call failed"));
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturns[0] = false; // file1.dat, first try
  ts.removeReturnsCount = 1;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->commitTxn(txn, &ts), F("commitTxn failed"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verify(ts.removeCallCount == 3, F("expected two tries at file1.dat, then the .cmt file"));
}

void testApply_unknownSharingRemovesNothing(TestInvocation* t) {
  t->setName(F("A commit removes nothing when it can't tell whether a rename happened"));
  errThrown = false;
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onChainSharingReturn = sdstorage::ChainSharing::UNKNOWN;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onRemoveEntryOnlyReturn = true;
  t->verify(!sdStorage->commitTxn(txn, &ts), F("commitTxn should have failed"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been removed"));
  t->verify(ts.removeEntryOnlyCaptor == nullptr, F("no entry should have been removed"));
}

void testApply_loseRemovesNothingItCantTell(TestInvocation* t) {
  t->setName(F("Applying with loseUnappliable removes nothing when it can't tell whether a rename happened"));
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onChainSharingReturn = sdstorage::ChainSharing::UNKNOWN;
  ts.onRemoveReturn = true;
  ts.onRemoveEntryOnlyReturn = true;
  t->verify(!helper.applyChanges(sdStorage, txn, true, &ts), F("applyChanges should have failed"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been removed"));
  t->verify(!helper.didLoseFiles(sdStorage), F("didLoseFiles() should be false"));
  delete txn;
}

void testApply_loseKeepsAFileSharingItsChain(TestInvocation* t) {
  t->setName(F("Applying with loseUnappliable keeps a file that shares its tmp file's chain"));
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onChainSharingReturn = sdstorage::ChainSharing::SHARED;
  ts.onRemoveEntryOnlyReturn = false; // as on SdFat
  ts.onRemoveReturn = true;
  t->verify(!helper.applyChanges(sdStorage, txn, true, &ts), F("applyChanges should have failed"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been removed"));
  delete txn;
}

void testApply_loseGoesOnToTheNextFile(TestInvocation* t) {
  t->setName(F("Applying with loseUnappliable goes on past a file it can't make missing"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists
  ts.onExistsReturn[1] = false; // file1's tmp file does not exist yet
  ts.onExistsReturn[2] = true; // file2.dat exists
  ts.onExistsReturn[3] = false; // file2's tmp file does not exist yet
  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"), F("file2.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  // Whichever file comes first can't be removed: not on any try, nor to make it missing
  for (uint8_t i = 0; i < 4; i++) {
    ts.onRemoveReturns[i] = false;
  }
  ts.removeReturnsCount = 4;
  ts.onRemoveReturn = true;
  ts.onRenameReturn = true;
  t->verify(!helper.applyChanges(sdStorage, txn, true, &ts), F("applyChanges should report the first file unapplied"));
  t->verify(ts.renameCallCount == 1, F("the second file wasn't applied"));
  delete txn;
}

void testApply_unremovableTombstoneIsntLost(TestInvocation* t) {
  t->setName(F("A delete finished by removing only the entry doesn't count as a lost file"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists for txn
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet
  ts.onExistsReturn[2] = true; // file1.dat exists for erase
  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  t->verify(sdStorage->erase(&ts, F("file1.dat"), txn), F("erase call failed"));
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRemoveReturn = false;
  ts.onRemoveEntryOnlyReturn = true;
  t->verify(helper.applyChanges(sdStorage, txn, true, &ts), F("applyChanges failed"));
  t->verify(!helper.didLoseFiles(sdStorage), F("didLoseFiles() should be false"));
  delete txn;
}

void testCommit_failureBlocksNewTxnsUntilBegin(TestInvocation* t) {
  t->setName(F("After a commit fails, no transaction begins until begin() runs again"));
  errThrown = false;
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onRenameReturns[0] = true; // .txn to .cmt
  ts.renameReturnsCount = 1;
  ts.onRenameReturn = false; // tmp to newFile.dat never works
  ts.onRemoveReturn = true;
  t->verify(!sdStorage->commitTxn(txn, &ts), F("commitTxn should have failed"));
  MockSdFat::TestState blockedTs;
  Transaction* blocked = beginNewFileTxn(&blockedTs);
  t->verify(blocked == nullptr, F("a transaction began before begin() ran again"));
  delete blocked;
  MockSdFat::TestState recoveryTs;
  t->verify(sdStorage->begin(&recoveryTs), F("begin() failed"));
  MockSdFat::TestState afterTs;
  Transaction* after = beginNewFileTxn(&afterTs);
  t->verify(after != nullptr, F("no transaction began after begin()"));
  delete after;
}

// A commit file naming one change: newFile.dat from 1.tmp.
char* oneChangeCommitData() {
  return helper.withTrailer("/TESTROOT/newFile.dat=/TESTROOT/~WORK/1.tmp\n");
}

void testFsck_txnTwinOfCommitIsRemovedAlone(TestInvocation* t) {
  t->setName(F("fsck() removes only the entry of a .txn sharing its commit file's chain"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onLoadData = oneChangeCommitData();
  ts.onChainSharingReturns[0] = sdstorage::ChainSharing::SHARED; // 0.txn and 0.CMT
  ts.chainSharingReturnsCount = 1;
  ts.onRemoveEntryOnlyReturn = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(helper.finishCommit(sdStorage, "0.CMT", &ts), F("the work dir should be clean"));
  t->verifyEqual(ts.removeEntryOnlyCaptor, F("/TESTROOT/~WORK/0.txn"), F("the .txn entry wasn't removed alone"));
  t->verify(contains(ts.removeCaptor, F("0.cmt")), F("the commit file wasn't removed"));
}

void testFsck_unknownTxnTwinKeepsCommitFile(TestInvocation* t) {
  t->setName(F("fsck() keeps a commit file when it can't tell whether its .txn shares the chain"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onLoadData = oneChangeCommitData();
  ts.onChainSharingReturns[0] = sdstorage::ChainSharing::UNKNOWN; // 0.txn and 0.CMT
  ts.chainSharingReturnsCount = 1;
  ts.onRemoveEntryOnlyReturn = true;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(!helper.finishCommit(sdStorage, "0.CMT", &ts), F("the work dir shouldn't be clean"));
  t->verify(ts.removeEntryOnlyCaptor == nullptr, F("no entry should have been removed alone"));
  t->verify(!contains(ts.removeCaptor, F("0.cmt")), F("the commit file was removed"));
}

void testFsck_leftoverTwinIsRemovedAlone(TestInvocation* t) {
  t->setName(F("fsck() removes only the entry of a tmp file sharing its scratch copy's chain"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onChainSharingReturn = sdstorage::ChainSharing::SHARED;
  ts.onRemoveEntryOnlyReturn = true;
  ts.onRemoveReturn = true;
  helper.resetRecoveryResult(sdStorage);
  t->verify(helper.removeLeftover(sdStorage, "A.TMP", &ts), F("the work dir should be clean"));
  t->verifyEqual(ts.removeEntryOnlyCaptor, F("/TESTROOT/~WORK/A.TMP"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been removed with its chain"));
  t->verify(sdStorage->getRecoveryResult() == SDStorage::RecoveryResult::ROLLED_BACK, F("expected ROLLED_BACK"));
  helper.resetRecoveryResult(sdStorage);
}

void testFsck_leftoverOfUnknownSharingIsKept(TestInvocation* t) {
  t->setName(F("fsck() keeps a tmp file when it can't tell whether it shares a chain"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onChainSharingReturn = sdstorage::ChainSharing::UNKNOWN;
  ts.onRemoveEntryOnlyReturn = true;
  ts.onRemoveReturn = true;
  t->verify(!helper.removeLeftover(sdStorage, "A.TMP", &ts), F("the work dir shouldn't be clean"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been removed"));
  t->verify(ts.removeEntryOnlyCaptor == nullptr, F("no entry should have been removed"));
}

void testFsck_leftoverCommitFileIsKept(TestInvocation* t) {
  t->setName(F("fsck() never removes a commit file as a leftover"));
  MockSdFat::TestState ts;
  ts.onRemoveReturn = true;
  t->verify(!helper.removeLeftover(sdStorage, "0.CMT", &ts), F("the work dir shouldn't be clean"));
  t->verify(ts.removeCallCount == 0, F("the commit file was removed"));
}

void testFsck_tornMoveFoundBehindAGap(TestInvocation* t) {
  t->setName(F("fsck() finds a torn move into any ~LOST dir, not just the last"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onListDirNames = strdup("2/\n5/\n");
  ts.onChainSharingReturns[0] = sdstorage::ChainSharing::SEPARATE; // ~LOST/2
  ts.onChainSharingReturns[1] = sdstorage::ChainSharing::SHARED; // ~LOST/5
  ts.chainSharingReturnsCount = 2;
  ts.onRemoveEntryOnlyReturn = true;
  helper.resetRecoveryResult(sdStorage);
  t->verify(helper.removeTornWorkDirMove(sdStorage, &ts), F("removeTornWorkDirMove failed"));
  t->verifyEqual(ts.removeEntryOnlyCaptor, F("/TESTROOT/~WORK"), F("the work dir's entry wasn't removed"));
  t->verify(sdStorage->getRecoveryResult() == SDStorage::RecoveryResult::MOVED_WORK_DIR,
      F("expected MOVED_WORK_DIR"));
  helper.resetRecoveryResult(sdStorage);
}

void testFsck_tornMoveCheckFailsWhenItCantTell(TestInvocation* t) {
  t->setName(F("fsck() fails its torn-move check when it can't tell whether ~WORK shares a ~LOST dir"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onListDirNames = strdup("1/\n");
  ts.onChainSharingReturn = sdstorage::ChainSharing::UNKNOWN;
  ts.onRemoveEntryOnlyReturn = true;
  t->verify(!helper.removeTornWorkDirMove(sdStorage, &ts), F("removeTornWorkDirMove should fail"));
  t->verify(ts.removeEntryOnlyCaptor == nullptr, F("no entry should have been removed"));
}

// Reads data through a ChecksumReader into buffer, null-terminated.
// Returns what verify() then says.
bool readChecked(const char* data, char* buffer, size_t bufferSize) {
  StringStream src(data);
  ChecksumReader reader(&src);
  size_t length = 0;
  int c;
  while ((c = reader.read()) >= 0 && length + 1 < bufferSize) {
    buffer[length++] = (char)c;
  }
  buffer[length] = '\0';
  return reader.verify();
}

void testCrc32_knownVector(TestInvocation* t) {
  t->setName(F("CRC-32 of the standard check string"));
  uint32_t crc = FileChecksum::INITIAL;
  const char* text = "123456789";
  for (const char* p = text; *p; p++) {
    FileChecksum::update(&crc, (uint8_t)*p);
  }
  char trailer[FileChecksum::TRAILER_LENGTH + 1];
  FileChecksum::formatTrailer(crc, trailer);
  t->verifyEqual(trailer, F("\n#cbf43926\n"));
}

void testChecksum_roundTrip(TestInvocation* t) {
  t->setName(F("Checksum writer and reader round-trip"));
  StringStream out;
  ChecksumWriter writer(&out);
  for (const char* p = "a=1\nb=2\n"; *p; p++) {
    writer.write((uint8_t)*p);
  }
  t->verify(writer.finish(), F("finish() failed"));
  t->verify(helper.hasValidTrailer(out.get(), "a=1\nb=2\n"), F("wrong trailer written"));
  out.toInStream();
  ChecksumReader reader(&out);
  char buffer[32];
  size_t length = 0;
  int c;
  while (reader.available() && (c = reader.read()) >= 0 && length + 1 < sizeof(buffer)) {
    buffer[length++] = (char)c;
  }
  buffer[length] = '\0';
  t->verifyEqual(buffer, F("a=1\nb=2\n"));
  t->verify(reader.read() == -1, F("read() served a trailer byte"));
  t->verify(reader.verify(), F("verify() failed"));
}

void testChecksum_writeFails(TestInvocation* t) {
  t->setName(F("Checksum writer reports a failed write"));
  StringStream out(4);
  ChecksumWriter writer(&out);
  for (const char* p = "a=1\n"; *p; p++) {
    writer.write((uint8_t)*p);
  }
  t->verify(!writer.finish(), F("finish() should fail when the trailer doesn't fit"));
}

void testChecksum_flippedByte(TestInvocation* t) {
  t->setName(F("Checksum reader rejects a changed byte"));
  char* data = helper.withTrailer("a=1\nb=2\n");
  data[2] = '9';
  char buffer[32];
  t->verify(!readChecked(data, buffer, sizeof(buffer)), F("verify() should fail"));
  free(data);
}

void testChecksum_missingTrailer(TestInvocation* t) {
  t->setName(F("Checksum reader rejects a file without a trailer"));
  char buffer[32];
  t->verify(!readChecked("a=1\nb=2\nc=3\nd=4\n", buffer, sizeof(buffer)), F("verify() should fail"));
}

void testChecksum_cutShort(TestInvocation* t) {
  t->setName(F("Checksum reader rejects a file cut short"));
  char* data = helper.withTrailer("a=1\nb=2\n");
  data[strlen(data) - 4] = '\0';
  char buffer[32];
  t->verify(!readChecked(data, buffer, sizeof(buffer)), F("verify() should fail"));
  free(data);
}

void testChecksum_tooShortFile(TestInvocation* t) {
  t->setName(F("Checksum reader rejects a file shorter than a trailer"));
  char buffer[32];
  t->verify(!readChecked("abcde", buffer, sizeof(buffer)), F("verify() should fail"));
  t->verifyEqual(buffer, F(""));
}

void testChecksum_emptyFile(TestInvocation* t) {
  t->setName(F("Checksum reader rejects an empty file"));
  char buffer[32];
  t->verify(!readChecked("", buffer, sizeof(buffer)), F("verify() should fail"));
  t->verifyEqual(buffer, F(""));
}

void testContentBoundFile_hidesTrailer(TestInvocation* t) {
  t->setName(F("ContentBoundFile stops at the trailer"));
  char* data = helper.withTrailer("k1|a\nk2|b\n");
  uint16_t bytesRead = 0;
  MockIndexFile file(data, &bytesRead);
  ContentBoundFile<MockIndexFile> bounded(file);
  t->verify(bounded.size() == 10, F("size() should be the content's length"));
  t->verify(bounded.seek(10), F("seek() to the end of the content failed"));
  t->verify(bounded.available() == 0, F("available() should be 0 at the trailer"));
  t->verify(bounded.read() == -1, F("read() served a trailer byte"));
  t->verify(!bounded.seek(11), F("seek() into the trailer should fail"));
  t->verify(bounded.seek(0) && bounded.read() == 'k', F("read() from the start failed"));
  free(data);
}

void testContentBoundFile_shorterThanTrailer(TestInvocation* t) {
  t->setName(F("ContentBoundFile over a file shorter than a trailer is empty"));
  uint16_t bytesRead = 0;
  MockIndexFile file("abc", &bytesRead);
  ContentBoundFile<MockIndexFile> bounded(file);
  t->verify(bounded.size() == 0, F("size() should be 0"));
  t->verify(bounded.read() == -1, F("read() should return -1"));
}

void testLoad_damagedFileIsDamaged(TestInvocation* t) {
  t->setName(F("load() of a file whose checksum doesn't match reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = helper.withTrailer(F("foo=bar\n"));
  ts.onLoadData[5] = 'c';
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::DAMAGED,
      F("load() of a damaged file should report DAMAGED"));
}

void testLoad_noTrailerIsDamaged(TestInvocation* t) {
  t->setName(F("load() of a file without a checksum reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = strdup(F("foo=bar\nbaz=qux\n"));
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::DAMAGED,
      F("load() of a file without a trailer should report DAMAGED"));
}

// Refuses whatever it loads, as a DTO does whose content it can't accept.
class RefusingDTO : public StreamableDTO {
  protected:
    bool afterLoad() override { return false; };
};

// Refuses its first line, so the rest of the file is never parsed.
class EarlyRefusingDTO : public StreamableDTO {
  protected:
    bool parseLine(uint16_t lineNumber, const char* line) override {
      (void)lineNumber;
      (void)line;
      return false;
    };
};

void testLoad_missingFileIsMissing(TestInvocation* t) {
  t->setName(F("load() of a missing file reports MISSING and leaves the DTO alone"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myFile.dat doesn't exist
  StreamableDTO dto;
  dto.put("foo", "kept");
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::MISSING, F("expected MISSING"));
  t->verifyEqual(dto.get(F("foo")), F("kept"));
}

void testLoad_dtoRefusalIsRejected(TestInvocation* t) {
  t->setName(F("load() of a whole file the DTO refuses reports REJECTED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = helper.withTrailer(F("foo=bar\n"));
  RefusingDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::REJECTED, F("expected REJECTED"));
}

void testLoad_damagedAndUnparseableIsDamaged(TestInvocation* t) {
  t->setName(F("load() of a damaged file the DTO also refuses reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = helper.withTrailer(F("foo=bar\n"));
  ts.onLoadData[5] = 'c';
  RefusingDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::DAMAGED, F("expected DAMAGED"));
}

void testLoad_earlyRefusalIsRejected(TestInvocation* t) {
  t->setName(F("load() of a whole file the DTO refuses at its first line reports REJECTED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = helper.withTrailer(F("foo=bar\nbaz=qux\n"));
  EarlyRefusingDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::REJECTED, F("expected REJECTED"));
}

void testLoad_damagedEarlyRefusalIsDamaged(TestInvocation* t) {
  t->setName(F("load() of a damaged file the DTO refuses at its first line reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = helper.withTrailer(F("foo=bar\nbaz=qux\n"));
  ts.onLoadData[10] = 'X';
  EarlyRefusingDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::DAMAGED, F("expected DAMAGED"));
}

void testLoad_cardErrorFindingFileIsUnreadable(TestInvocation* t) {
  t->setName(F("load() reports UNREADABLE when the card fails while finding the file"));
  MockSdFat::TestState ts;
  ts.onFindFileFails = true;
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testLoad_erasedInTxnIsMissing(TestInvocation* t) {
  t->setName(F("load() in a transaction that erased the file reports MISSING"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // file1.dat exists for txn
  ts.onExistsReturn[1] = false; // file1's temp file does not exist yet
  ts.onExistsReturn[2] = true; // file1.dat exists for erase
  Transaction* txn = sdStorage->beginTxn(&ts, F("file1.dat"));
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  t->verify(sdStorage->erase(&ts, F("file1.dat"), txn), F("erase call failed"));
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // the committed file is still on the card
  ts.onLoadData = helper.withTrailer(F("foo=bar\n"));
  StreamableDTO dto;
  t->verify(sdStorage->load(F("file1.dat"), &dto, &ts, txn) == FileStatus::MISSING, F("expected MISSING"));
  delete txn;
}

void testLoad_unreadableFile(TestInvocation* t) {
  t->setName(F("load() of a file that can't be opened reports UNREADABLE"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadFileFails = true;
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testLoad_badNameIsUnreadable(TestInvocation* t) {
  t->setName(F("load() of a name that isn't a valid 8.3 name reports UNREADABLE"));
  MockSdFat::TestState ts;
  StreamableDTO dto;
  t->verify(sdStorage->load(F("muchtoolongname.dat"), &dto, &ts) == FileStatus::UNREADABLE,
      F("expected UNREADABLE"));
}

void testSave_writesTrailer(TestInvocation* t) {
  t->setName(F("save() ends the file with its checksum"));
  MockSdFat::TestState ts;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onExistsReturn[0] = false; // /TESTROOT/writeMe.dat exists?
  ts.onExistsReturn[1] = true;  // /TESTROOT exists?
  ts.onIsDirectoryReturn = true; // /TESTROOT is a dir
  StreamableDTO dto;
  dto.put("def", "ghi");
  t->verify(sdStorage->save(&ts, F("writeMe.dat"), &dto), F("Save failed"));
  t->verify(helper.hasValidTrailer(ts.writeDataCaptor.get(), F("def=ghi\n")), F("Unexpected data written"));
}

void testBeginTxn_writesTrailer(TestInvocation* t) {
  t->setName(F("A transaction file ends with its checksum"));
  MockSdFat::TestState ts;
  Transaction* txn = beginNewFileTxn(&ts);
  t->verify(txn != nullptr, F("beginTxn failed"));
  t->verify(helper.endsWithValidTrailer(ts.writeTxnDataCaptor.get()), F("the transaction file has no valid trailer"));
  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testSimpleRead_rejectsDamagedFile(TestInvocation* t) {
  t->setName(F("Simple storage fails to read a file whose checksum doesn't match"));
  MockSdFat::TestState ts;
  ts.onReadTextData = helper.withTrailer(F("ABCD1234"));
  ts.onReadTextData[0] = 'X';
  // Room for the trailer too, so only the check can fail the read
  char buffer[32] = "stale";
  t->verify(!sdStorage->getSimpleSDStorage()->read(F("simple.txt"), buffer, sizeof(buffer), &ts),
        F("Read of a damaged file should fail"));
  t->verifyEqual(buffer, F(""), F("The buffer should be left empty"));
}

void testSeqCurrent_damagedSequenceFails(TestInvocation* t) {
  t->setName(F("Sequence current() - a damaged file fails"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // mySeq.seq exists
  ts.onLoadData = helper.withTrailer(F("v=42\n"));
  ts.onLoadData[2] = '5';
  errThrown = false;
  t->verify(sdStorage->seqCurrent(Sequence(F("mySeq")), &ts) == 0, F("Expected 0"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
}

void testFsck_rollbackIsReported(TestInvocation* t) {
  t->setName(F("fsck() reports ROLLED_BACK when it removes a leftover transaction file"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = false; // no twin
  ts.onRemoveReturn = true;
  helper.resetRecoveryResult(sdStorage);
  t->verify(helper.removeLeftover(sdStorage, "0.TXN", &ts), F("the work dir should be clean"));
  t->verify(sdStorage->getRecoveryResult() == SDStorage::RecoveryResult::ROLLED_BACK, F("expected ROLLED_BACK"));
  helper.resetRecoveryResult(sdStorage);
}

void testFsck_keptLeftoverIsntRolledBack(TestInvocation* t) {
  t->setName(F("fsck() doesn't report ROLLED_BACK for a leftover it couldn't remove"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = false; // no twin
  ts.onRemoveReturn = false;
  helper.resetRecoveryResult(sdStorage);
  t->verify(!helper.removeLeftover(sdStorage, "0.TXN", &ts), F("the work dir shouldn't be clean"));
  t->verify(sdStorage->getRecoveryResult() == SDStorage::RecoveryResult::NONE, F("expected NONE"));
}

void testIdxCheck_ok(TestInvocation* t) {
  t->setName(F("idxCheck() of a whole index reports OK"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  t->verify(sdStorage->idxCheck(Index(F("myIndex")), &ts) == FileStatus::OK, F("expected OK"));
}

void testIdxCheck_missing(TestInvocation* t) {
  t->setName(F("idxCheck() of an index that doesn't exist reports MISSING"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false;
  t->verify(sdStorage->idxCheck(Index(F("myIndex")), &ts) == FileStatus::MISSING, F("expected MISSING"));
}

void testIdxCheck_damaged(TestInvocation* t) {
  t->setName(F("idxCheck() of an index whose checksum doesn't match reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  ts.onReadIdxData[1] = 'X';
  t->verify(sdStorage->idxCheck(Index(F("myIndex")), &ts) == FileStatus::DAMAGED, F("expected DAMAGED"));
}

void testIdxCheck_unreadable(TestInvocation* t) {
  t->setName(F("idxCheck() of an index the card can't open reports UNREADABLE"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onReadIdxFails = true;
  t->verify(sdStorage->idxCheck(Index(F("myIndex")), &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testSeqCheck_ok(TestInvocation* t) {
  t->setName(F("seqCheck() of a whole sequence reports OK"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=42\n"));
  t->verify(sdStorage->seqCheck(Sequence(F("mySeq")), &ts) == FileStatus::OK, F("expected OK"));
}

void testSeqCheck_missing(TestInvocation* t) {
  t->setName(F("seqCheck() of a sequence never written reports MISSING"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false;
  t->verify(sdStorage->seqCheck(Sequence(F("mySeq")), &ts) == FileStatus::MISSING, F("expected MISSING"));
}

void testSeqCheck_damaged(TestInvocation* t) {
  t->setName(F("seqCheck() of a sequence whose checksum doesn't match reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=42\n"));
  ts.onLoadData[2] = '5';
  errThrown = false;
  t->verify(sdStorage->seqCheck(Sequence(F("mySeq")), &ts) == FileStatus::DAMAGED, F("expected DAMAGED"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
}

void testSeqCheck_zeroValueIsDamaged(TestInvocation* t) {
  t->setName(F("seqCheck() of a whole sequence file holding 0 reports DAMAGED"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = helper.withTrailer(F("v=0\n"));
  t->verify(sdStorage->seqCheck(Sequence(F("mySeq")), &ts) == FileStatus::DAMAGED, F("expected DAMAGED"));
}

void testLoad_readErrorIsUnreadable(TestInvocation* t) {
  t->setName(F("load() reports UNREADABLE when the card fails part way through the file"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myFile.dat exists
  ts.onLoadData = strdup(F("foo=bar\n")); // cut short by the error, no checksum line
  ts.onReadError = true;
  StreamableDTO dto;
  t->verify(sdStorage->load(F("myFile.dat"), &dto, &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testIdxCheck_readErrorIsUnreadable(TestInvocation* t) {
  t->setName(F("idxCheck() reports UNREADABLE when the card fails part way through the index"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onReadIdxData = strdup(F("ear=6\n"));
  ts.onReadError = true;
  t->verify(sdStorage->idxCheck(Index(F("myIndex")), &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testIdxCheck_cardErrorFindingFileIsUnreadable(TestInvocation* t) {
  t->setName(F("idxCheck() reports UNREADABLE when the card fails while finding the index"));
  MockSdFat::TestState ts;
  ts.onFindFileFails = true;
  t->verify(sdStorage->idxCheck(Index(F("myIndex")), &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testSeqCheck_cardErrorFindingFileIsUnreadable(TestInvocation* t) {
  t->setName(F("seqCheck() reports UNREADABLE when the card fails while finding the sequence"));
  MockSdFat::TestState ts;
  ts.onFindFileFails = true;
  t->verify(sdStorage->seqCheck(Sequence(F("mySeq")), &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testSeqCheck_readErrorIsUnreadable(TestInvocation* t) {
  t->setName(F("seqCheck() reports UNREADABLE when the card fails part way through the sequence"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;
  ts.onLoadData = strdup(F("v=4"));
  ts.onReadError = true;
  t->verify(sdStorage->seqCheck(Sequence(F("mySeq")), &ts) == FileStatus::UNREADABLE, F("expected UNREADABLE"));
}

void testSeqNext_cardErrorFindingFileFails(TestInvocation* t) {
  t->setName(F("Sequence next() fails, writing nothing, when the card fails while finding the file"));
  MockSdFat::TestState ts;
  ts.onFindFileFails = true;
  ts.onExistsReturn[0] = false; // a stat that failed, read as "not written yet"
  ts.onExistsReturn[1] = true;  // the stat in beginTxn finds the file
  ts.onExistsReturn[2] = false; // cardSeq's tmp file doesn't exist yet
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  errThrown = false;
  t->verify(sdStorage->seqNext(&ts, Sequence(F("cardSeq"))) == 0, F("Expected 0, not a restart at 1"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
  t->verify(!ts.writeDataCaptor.get() || strlen(ts.writeDataCaptor.get()) == 0, F("Should not have written anything"));
}

void testSeqCurrent_cardErrorFindingFileFails(TestInvocation* t) {
  t->setName(F("Sequence current() fails without errFunction when the card fails while finding the file"));
  MockSdFat::TestState ts;
  ts.onFindFileFails = true;
  errThrown = false;
  t->verify(sdStorage->seqCurrent(Sequence(F("mySeq")), &ts) == 0, F("Expected 0"));
  t->verify(!errThrown, F("errFunction shouldn't have been called"));
}

// Records what listDir() reports, as "NAME," for a file and "NAME/," for a
// directory, stopping after stopAfter entries.
struct ListedNames {
  char names[64] = "";
  uint8_t count = 0;
  uint8_t stopAfter = 255;
};

bool recordListed(const char* name, bool isDir, void* context) {
  ListedNames* listed = static_cast<ListedNames*>(context);
  strncat(listed->names, name, sizeof(listed->names) - strlen(listed->names) - 1);
  strncat(listed->names, isDir ? "/," : ",", sizeof(listed->names) - strlen(listed->names) - 1);
  listed->count++;
  return listed->count < listed->stopAfter;
}

void testListDir_reportsEntries(TestInvocation* t) {
  t->setName(F("listDir() reports each entry, and whether it's a directory"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("A.DAT\nSUB/\n");
  ListedNames listed;
  t->verify(sdStorage->listDir(F("MYDIR"), recordListed, &listed, &ts), F("listDir failed"));
  t->verifyEqual(listed.names, F("A.DAT,SUB/,"));
}

void testListDir_skipsWorkAndLostDirs(TestInvocation* t) {
  t->setName(F("listDir() of the root skips the work and lost-and-found dirs"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("~WORK/\n~LOST/\nA.DAT\n");
  ListedNames listed;
  t->verify(sdStorage->listDir(F("/"), recordListed, &listed, &ts), F("listDir failed"));
  t->verifyEqual(listed.names, F("A.DAT,"));
}

void testListDir_stopsWhenCallbackReturnsFalse(TestInvocation* t) {
  t->setName(F("listDir() stops when its callback returns false"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("A.DAT\nB.DAT\n");
  ListedNames listed;
  listed.stopAfter = 1;
  t->verify(sdStorage->listDir(F("MYDIR"), recordListed, &listed, &ts), F("listDir failed"));
  t->verifyEqual(listed.names, F("A.DAT,"));
}

void testListDir_badNameFails(TestInvocation* t) {
  t->setName(F("listDir() of a name that isn't a valid 8.3 name fails"));
  MockSdFat::TestState ts;
  ts.onListDirNames = strdup("A.DAT\n");
  ListedNames listed;
  t->verify(!sdStorage->listDir(F("muchtoolongname"), recordListed, &listed, &ts), F("listDir should fail"));
  t->verify(listed.count == 0, F("nothing should have been listed"));
}

void testIdxClear_writesEmptyIndex(TestInvocation* t) {
  t->setName(F("idxClear() writes an index holding only its checksum line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->idxClear(&ts, Index(F("myIndex"))), F("idxClear failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("")), F("expected an empty index"));
}

void testIdxClear_ignoresDamagedIndex(TestInvocation* t) {
  t->setName(F("idxClear() replaces a damaged index without reading it"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  ts.onReadIdxData[1] = 'X';
  t->verify(sdStorage->idxClear(&ts, Index(F("myIndex"))), F("idxClear failed"));
  t->verify(ts.idxBytesRead == 0 && ts.readIdxFilenameCaptor == nullptr, F("the old index shouldn't be read"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("")), F("expected an empty index"));
}

void testIdxClear_missingIndex(TestInvocation* t) {
  t->setName(F("idxClear() of an index that doesn't exist yet writes an empty one"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false; // myIndex.idx doesn't exist
  ts.onExistsReturn[1] = true;  // its dir exists
  ts.onIsDirectoryReturn = true;
  ts.onExistsReturn[2] = false; // myIndex's tmp file doesn't exist yet
  ts.onExistsReturn[3] = false; // getReadSource: tmp still doesn't exist
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(sdStorage->idxClear(&ts, Index(F("myIndex"))), F("idxClear failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("")), F("expected an empty index"));
}

void testIdxClear_thenUpsertInSameTxn(TestInvocation* t) {
  t->setName(F("idxClear() then idxUpsert() in one transaction writes just the new line"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("beginTxn failed"));
  if (!t->passed()) return;
  ts.onExistsReturn[2] = false; // idxClear's getReadSource: no tmp yet
  t->verify(sdStorage->idxClear(&ts, myIdx, txn), F("idxClear failed"));
  ts.onExistsReturn[3] = true; // upsert's getReadSource: the cleared tmp file
  ts.onExistsReturn[4] = true; // upsert: the read source exists
  ts.onRenameReturn = true;    // scratch file swapped into place
  ts.onReadIdxData = strdup(ts.writeIdxDataCaptor.get());
  ts.writeIdxDataCaptor.reset();
  IndexEntry entry(F("gum"), F("2"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry, txn), F("upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("gum=2\n")), F("expected just gum=2"));
  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testMoveToLost_copiesThenErases(TestInvocation* t) {
  t->setName(F("moveToLost() copies a file into a new ~LOST dir as it is, then erases it"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;  // A.DAT exists
  ts.onExistsReturn[1] = false; // ~LOST/1 doesn't
  ts.onExistsReturn[2] = true;  // ~LOST does
  ts.onIsDirectoryReturn = false;
  ts.onRemoveReturn = true;
  ts.onReadTextData = helper.withTrailer(F("foo=bar\n"));
  ts.onReadTextData[1] = 'X';
  t->verify(sdStorage->moveToLost("A.DAT", false, &ts), F("moveToLost failed"));
  t->verifyEqual(ts.mkdirCaptor, F("/TESTROOT/~LOST/1"));
  t->verifyEqual(ts.writeTextFilenameCaptor, F("/TESTROOT/~LOST/1/A.DAT"));
  t->verifyEqual(ts.writeTextDataCaptor.get(), ts.onReadTextData);
  t->verifyEqual(ts.removeCaptor, F("/TESTROOT/A.DAT"));
}

void testMoveToLost_copyFailsErasesNothing(TestInvocation* t) {
  t->setName(F("moveToLost() erases nothing when the copy fails"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true;  // A.DAT exists
  ts.onExistsReturn[1] = false; // ~LOST/1 doesn't
  ts.onExistsReturn[2] = true;  // ~LOST does
  ts.onIsDirectoryReturn = false;
  ts.onRemoveReturn = true;
  ts.onReadTextData = helper.withTrailer(F("foo=bar\n"));
  ts.onWriteTextFails = true;
  t->verify(!sdStorage->moveToLost("A.DAT", false, &ts), F("moveToLost should fail"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been erased"));
}

void testMoveToLost_missingFile(TestInvocation* t) {
  t->setName(F("moveToLost() of a missing file fails and writes nothing"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = false;
  t->verify(!sdStorage->moveToLost("A.DAT", false, &ts), F("moveToLost should fail"));
  t->verify(ts.writeTextFilenameCaptor == nullptr && ts.mkdirCaptor == nullptr, F("nothing should have been written"));
}

void testMoveToLost_lostFullLeavesOriginal(TestInvocation* t) {
  t->setName(F("moveToLost() with every ~LOST dir taken fails, leaving the file"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true; // A.DAT, and ~LOST/1 to ~LOST/999
  ts.onIsDirectoryReturn = false;
  ts.onRemoveReturn = true;
  ts.onReadTextData = helper.withTrailer(F("foo=bar\n"));
  t->verify(!sdStorage->moveToLost("A.DAT", false, &ts), F("moveToLost should fail"));
  t->verify(ts.mkdirCaptor == nullptr && ts.writeTextFilenameCaptor == nullptr, F("nothing should have been written"));
  t->verify(ts.removeCallCount == 0, F("nothing should have been erased"));
}

void testFsck_damagedCommitFileIsntApplied(TestInvocation* t) {
  t->setName(F("fsck() applies nothing from a commit file whose checksum doesn't match"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  ts.onLoadData = oneChangeCommitData();
  ts.onLoadData[1] = 'X';
  ts.onChainSharingReturns[0] = sdstorage::ChainSharing::SEPARATE; // 0.txn and 0.CMT
  ts.chainSharingReturnsCount = 1;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  t->verify(!helper.finishCommit(sdStorage, "0.CMT", &ts), F("the work dir shouldn't be clean"));
  t->verify(ts.renameNewCaptor == nullptr, F("nothing should have been renamed"));
  t->verify(!contains(ts.removeCaptor, F("0.cmt")), F("the commit file was removed"));
}

void testIdxUpsert_writesTrailer(TestInvocation* t) {
  t->setName(F("Index upsert ends the rewritten index with its checksum"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;     // scratch file swapped into place as the staged tmp file
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  IndexEntry entry(F("gum"), F("2"));
  t->verify(sdStorage->idxUpsert(&ts, myIdx, &entry, txn), F("Upsert failed"));
  t->verify(helper.hasValidTrailer(ts.writeIdxDataCaptor.get(), F("ear=6\nfan=1\ngum=2\n")),
        F("Unexpected index written"));
  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxUpsert_rejectsDamagedIndex(TestInvocation* t) {
  t->setName(F("Index upsert fails on a damaged index, aborting its implicit transaction"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  ts.onReadIdxData[1] = 'x';
  IndexEntry entry(F("gum"), F("2"));
  t->verify(!sdStorage->idxUpsert(&ts, Index(F("myIndex")), &entry), F("Upsert of a damaged index should fail"));
  t->verify(ts.renameNewCaptor == nullptr, F("Nothing should have been renamed"));
  t->verify(endsWith(ts.removeCaptor, F(".txn")), F("The implicit transaction wasn't aborted"));
}

void testIdxUpsert_damagedIndexInTxnFails(TestInvocation* t) {
  t->setName(F("Index upsert in a transaction fails on a damaged index, keeping the staged copy"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxUpsert: readSource (original) exists -> stage+swap path
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  ts.onReadIdxData[1] = 'x';
  IndexEntry entry(F("egg"), F("2"));
  t->verify(!sdStorage->idxUpsert(&ts, myIdx, &entry, txn), F("Upsert of a damaged index should fail"));
  t->verify(ts.renameNewCaptor == nullptr, F("The scratch copy shouldn't have replaced the staged one"));
  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxLookup_ignoresTrailerLine(TestInvocation* t) {
  t->setName(F("Index lookup never finds the checksum trailer as a key"));
  MockSdFat::TestState ts;
  ts.onExistsAlways = true;
  ts.onExistsAlwaysReturn = true;
  // "!" sorts before "#", so a scan for the trailer's key reaches the trailer
  ts.onReadIdxData = helper.withTrailer(F("!a=3\n"));
  // The trailer's line, "#" and its hex digits, as a key
  char key[FileChecksum::TRAILER_LENGTH];
  strncpy(key, ts.onReadIdxData + strlen("!a=3\n") + 1, FileChecksum::TRAILER_LENGTH - 2);
  key[FileChecksum::TRAILER_LENGTH - 2] = '\0';
  Index myIdx(F("myIndex"));
  t->verify(!sdStorage->idxHasKey(myIdx, key, &ts), F("The trailer was found as a key"));
  t->verify(sdStorage->idxHasKey(myIdx, F("!a"), &ts), F("!a should have been found"));
}

void testIdxRemove_rejectsDamagedIndex(TestInvocation* t) {
  t->setName(F("Index remove in a transaction fails on a damaged index"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // idxRemove: readSource (original) exists
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  ts.onReadIdxData[1] = 'x';
  t->verify(!sdStorage->idxRemove(&ts, myIdx, F("fan"), txn), F("Remove from a damaged index should fail"));
  t->verify(ts.renameNewCaptor == nullptr, F("The scratch copy shouldn't have replaced the staged one"));
  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testIdxRename_rejectsDamagedIndex(TestInvocation* t) {
  t->setName(F("Index rename in a transaction fails on a damaged index"));
  MockSdFat::TestState ts;
  ts.onExistsReturn[0] = true; // myIndex.idx exists for txn
  ts.onExistsReturn[1] = false; // myIndex's tmp file doesn't exist yet
  Index myIdx(F("myIndex"));
  Transaction* txn = sdStorage->beginTxn(&ts, myIdx);
  t->verify(txn, F("Create transaction failed"));
  ts.onExistsReturn[2] = false; // getReadSource: tmp still doesn't exist -> readSource = original
  ts.onExistsReturn[3] = true;  // _idxScan's own exists() check on readSource
  ts.onRenameReturn = true;
  ts.onReadIdxData = helper.withTrailer(F("ear=6\nfan=1\n"));
  ts.onReadIdxData[1] = 'x';
  t->verify(!sdStorage->idxRename(&ts, myIdx, F("fan"), F("gum"), txn), F("Rename in a damaged index should fail"));
  t->verify(ts.renameNewCaptor == nullptr, F("The scratch copy shouldn't have replaced the staged one"));
  ts.onRemoveReturn = true;
  sdStorage->abortTxn(txn, &ts);
}

void testSave_failedWriteAborts(TestInvocation* t) {
  t->setName(F("save() whose write fails aborts its implicit transaction"));
  MockSdFat::TestState ts;
  ts.onRenameReturn = true;
  ts.onRemoveReturn = true;
  ts.onExistsReturn[0] = false; // /TESTROOT/writeMe.dat exists?
  ts.onExistsReturn[1] = true;  // /TESTROOT exists?
  ts.onIsDirectoryReturn = true; // /TESTROOT is a dir
  ts.onWriteFileFails = true;
  StreamableDTO dto;
  dto.put("def", "ghi");
  t->verify(!sdStorage->save(&ts, F("writeMe.dat"), &dto), F("save() should fail"));
  // Aborting removes the .txn and releases the lock; otherwise the next
  // save() of writeMe.dat waits on the lock forever
  t->verify(endsWith(ts.removeCaptor, F(".txn")), F("The implicit transaction wasn't aborted"));
}

void testChecksum_elevenByteFileThatIsntATrailer(TestInvocation* t) {
  t->setName(F("Checksum reader rejects a file a trailer long that isn't one"));
  char buffer[32];
  t->verify(!readChecked("0123456789\n", buffer, sizeof(buffer)), F("verify() should fail"));
  t->verifyEqual(buffer, F(""));
}

// A CID as a card sends it: maker 0x03, "SDSC1", the rest made up.
const uint8_t TEST_CID[SDStorage::CID_SIZE] = { 0x03, 'S', 'D', 'S', 'C', '1', '2', '8', 0x80,
                                                0x12, 0x34, 0x56, 0x78, 0x01, 0x4A, 0x9F };

void testReadCardCid(TestInvocation* t) {
  t->setName(F("readCardCid() copies the card's CID"));
  MockSdFat::TestState ts;
  ts.onReadCid = TEST_CID;
  uint8_t cid[SDStorage::CID_SIZE] = {};
  t->verify(sdStorage->readCardCid(cid, &ts), F("readCardCid failed"));
  t->verify(memcmp(cid, TEST_CID, SDStorage::CID_SIZE) == 0, F("Wrong CID"));
}

void testReadCardCid_fails(TestInvocation* t) {
  t->setName(F("readCardCid() leaves the buffer on a card error"));
  MockSdFat::TestState ts;
  uint8_t cid[SDStorage::CID_SIZE];
  memset(cid, 0xAA, sizeof(cid));
  t->verify(!sdStorage->readCardCid(cid, &ts), F("readCardCid should fail"));
  bool unchanged = true;
  for (uint8_t i = 0; i < SDStorage::CID_SIZE; i++) {
    unchanged = unchanged && cid[i] == 0xAA;
  }
  t->verify(unchanged, F("The buffer changed"));
}

void testReadCardCid_nullBuffer(TestInvocation* t) {
  t->setName(F("readCardCid() refuses a null buffer"));
  MockSdFat::TestState ts;
  ts.onReadCid = TEST_CID;
  t->verify(!sdStorage->readCardCid(nullptr, &ts), F("readCardCid should fail"));
}

#endif
