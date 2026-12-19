# SDStorage

## Introduction

**SDStorage** is a C++ library for Arduino that provides an easy way to persist and manage structured data objects (DTOs) on an SD card. It is built to work seamlessly with [**StreamableDTO**](https://github.com/danmowehhuk/StreamableDTO) objects, allowing you to save and load DTOs to files. In addition, SDStorage offers powerful features like native indexing for efficient record lookup and support for transactions to ensure data integrity when updating multiple objects at once.

**Key Features:**

- **[StreamableDTO](https://github.com/danmowehhuk/StreamableDTO) Persistence:** Designed specifically to save and load StreamableDTO objects to SD cards.
- **Native Indexes:** Create one or more indexes on any string-based key/value data (e.g., a field of your DTO). Lookups take O(log n) time, prefix searches O(log n) plus the matching keys, and writes O(n), all in O(1) memory, making them well-suited for low-memory embedded systems.
- **Prefix Searches:** Indexes support efficient prefix-based lookups. This allows you to retrieve all entries with keys matching a given prefix, which is perfect for building UI features like auto-complete (e.g., ComboBoxes that suggest entries as you type) or implementing trie-based searches.
- **Sequences:** Named, persistent `uint64_t` counters for generating unique, incrementing IDs (e.g., for filenames or record keys), backed by the SD card so they survive a restart.
- **Atomic Transactions:** SDStorage supports transactional updates, meaning you can group multiple operations (such as saving a DTO and updating several indexes) into one atomic unit.

## Installation

**Prerequisites:** SDStorage relies on the [**StreamableDTO**](https://github.com/danmowehhuk/StreamableDTO) library for DTO definitions, and [SdFat](https://github.com/greiman/SdFat) to interface with an SD card.

**Using the Library Manager (Arduino IDE):** Simply open the Arduino Library Manager, search for "SDStorage" and install it. (If the library is not yet in the Library Manager, you can install it manually as described below.) 

**Manual Installation:** Clone or download the SDStorage repository from GitHub. If downloading a ZIP, open Arduino IDE and go to Sketch > Include Library > Add .ZIP Library... and select the downloaded SDStorage.zip file. Alternatively, copy the SDStorage folder into your Arduino libraries directory. 

Once installed, you can include SDStorage in your sketch like any other library:
```cpp
#include <SDStorage.h>
#include <StreamableDTO.h>
```

> NOTE: SDStorage uses the FAT16 file format, so all filenames and directory names are case-insensitive
> and must conform to the 8.3 format (i.e., up to 8 characters for the name, and 3 for the extension).

## Basic Usage: Saving and Loading DTOs

Using SDStorage is straightforward for basic persistence of DTOs. First, initialize the SD card and the SDStorage system, then use the `save(...)` and `load(...)` methods to write to or read from files on the SD card.

**Initialization:** Create an SDStorage instance, specifying the SD chip select pin and a root directory name where data files will be kept. The boolean argument indicates that the root directory name is stored in flash (`PROGMEM`) versus RAM. For example:

```cpp
#define SD_CS_PIN    10                       // SD card chip select pin
static const char SD_ROOT[] PROGMEM = "DATA"; // Root folder for SDStorage files

// Optional error handling function (called on critical errors)
void haltOnError() {
    Serial.println(F("Critical SD error. Halting."));
    while(true) {}  // halt system
}

// Initialize SDStorage
SDStorage sdStorage(SD_CS_PIN, SD_ROOT, true, haltOnError);
```

In the above snippet, `SD_ROOT` is the name of the directory on the SD card where SDStorage will store all its files (e.g., `DATA`). You don't need to prepend any filenames with the root directory name. That will happen automatically.

After constructing the object, initialize it in your `setup()` by calling `sdStorage.begin()`. This mounts the SD card and prepares the storage system:

```cpp
if (!sdStorage.begin()) {
    Serial.println(F("SDStorage init failed"));
}
```

`begin()` fails if the root directory name is invalid, the card can't be mounted, the working directories can't be made, or a damaged work directory can't be moved into `~LOST` either (for instance, when `~LOST/1` to `~LOST/999` all exist). It also recovers saves that a reset or power loss interrupted (see [Transactions](#transactions-atomic-updates)), and `getRecoveryResult()` says what it did:

- `NONE`: nothing was left to recover.
- `ROLLED_BACK`: a transaction that was never committed was rolled back. Nothing saved changed, but an app that wants to be careful can check its indexes (see below).
- `FINISHED_COMMITS`: interrupted commits were finished.
- `LOST_FILES`: a commit's change couldn't be applied even after retries, so its file is now missing. The commit's other changes were applied.
- `MOVED_WORK_DIR`: the work directory couldn't be cleaned up, so it moved to `~LOST/<n>` under the root directory and a new one was made. The card is damaged.

SDStorage never deletes anything in `~LOST`, and `purge()` keeps it.

With SdFat (the Arduino build), SDStorage can't undo every rename a reset cut short. Such a rename can leave a file in `~LOST` sharing its data with a live file. Run a disk check (`chkdsk` or `fsck`) on the card before deleting anything from `~LOST`. The bare-AVR build (`NO_ARDUINO`) undoes them.

**Checksums:** every file SDStorage writes ends with a line holding a CRC-32 of the bytes before it. A read of a whole file checks it, and fails when the line is missing or doesn't match: `load()` (which reports `DAMAGED`), a `SimpleSDStorage` read, a sequence read (which fails, without calling `errFunction`), and the rewrite behind every index upsert, remove and rename, so a damaged index is never rewritten. A commit file that fails its check is applied in no part, and the work directory moves to `~LOST`. Index lookups and searches read only part of an index, so they don't check it.

To check one, `idxCheck(idx)` reads the whole index and `seqCheck(seq)` the sequence's file, each returning `OK`, `MISSING`, `DAMAGED` or `UNREADABLE` (as `load()` does, except that a sequence file that can't be parsed, or holds `0`, is `DAMAGED`, and a directory where the file should be is `UNREADABLE`). Reading a whole index takes time in proportion to its size, so an app might check its indexes at startup only when `getRecoveryResult()` isn't `NONE`, and its sequences every time.

Files written by SDStorage 1.x, or edited by hand or on a PC, have no valid checksum line, so the reads above fail on them. Lookups and searches in such an index can miss entries or return wrong values, since they take its last 11 bytes for the checksum line. A card used with 1.x must be purged or re-created.

**Rebuilding:** an index holds what can be found in the files it covers, so a damaged one can be rebuilt from them:

- `listDir(dir, f, context)` calls `f(name, isDir, context)` once per entry in a directory, one at a time, until `f` returns `false`. Listing the root (`"/"`) skips the work and lost-and-found directories. `f` may load, erase or `moveToLost()` the entry it's given, and write files in other directories.
- `idxClear(idx, txn)` replaces an index with an empty one without reading it. Follow it with an `idxUpsert(...)` for each entry, in the same transaction, then commit: a reset part way leaves the old index.
- `moveToLost(filename)` puts a file that won't load into a new numbered directory under `~LOST`, keeping its name: it copies the bytes as they are, then erases the original, so a reset part way leaves two separate copies. SDStorage never calls it on its own.
- `seqInit(seq, value)` sets a damaged sequence's value again.

```cpp
struct Rebuild {
    Transaction* txn;
    bool ok = true;
};

bool reindex(const char* name, bool isDir, void* context) {
    Rebuild* rebuild = static_cast<Rebuild*>(context);
    char path[20];
    snprintf(path, sizeof(path), "ITEMS/%s", name);
    MyDto dto;
    sdstorage::FileStatus status = isDir ? sdstorage::FileStatus::MISSING : sdStorage.load(path, &dto);
    if (status == sdstorage::FileStatus::OK) {
        IndexEntry entry(dto.getName(), name);
        rebuild->ok = sdStorage.idxUpsert(itemIndex, &entry, rebuild->txn);
    } else if (status == sdstorage::FileStatus::DAMAGED) {
        sdStorage.moveToLost(path);
    } else if (status == sdstorage::FileStatus::UNREADABLE) {
        // A card error: an index built without this file would hide it
        rebuild->ok = false;
    }
    // A REJECTED file stays where it is, out of the index, since it can't
    // be loaded
    return rebuild->ok;
}

Rebuild rebuild;
rebuild.txn = sdStorage.beginTxn(itemIndex);
if (rebuild.txn) {
    bool rebuilt = sdStorage.idxClear(itemIndex, rebuild.txn)
        && sdStorage.listDir("ITEMS", reindex, &rebuild) && rebuild.ok;
    if (rebuilt) {
        rebuilt = sdStorage.commitTxn(rebuild.txn);
    } else {
        sdStorage.abortTxn(rebuild.txn);
    }
}
```

**Saving a DTO:** Once initialized, saving a DTO to a file with `save(filename, dto)`. For example, using an untyped StreamableDTO or your custom DTO class:

```cpp
StreamableDTO config;
config.put("deviceName", "SensorA");
config.put("threshold", "42");
// ... populate DTO fields ...

const char* filename = "config1.dat";  // file will be "/DATA/config1.dat" on SD
if (sdStorage.save(filename, &config)) {
    Serial.println(F("DTO saved successfully!"));
} else {
    Serial.println(F("Failed to save DTO."));
}
```

**Loading a DTO:** To retrieve data, use `load(filename, dto)`. Provide the same file name and a DTO object to load into. It returns a `sdstorage::FileStatus`:

- `OK`: the file was read whole into the DTO.
- `MISSING`: there's no such file; the DTO is untouched.
- `DAMAGED`: its checksum line is missing or doesn't match (see Checksums).
- `REJECTED`: the file is whole, but the DTO refused it (a different type, a version it no longer reads, or content its `parseLine()` or `afterLoad()` refused).
- `UNREADABLE`: a bad file name, a directory, or a card error while reading the file.

```cpp
StreamableDTO configCopy;
if (sdStorage.load(filename, &configCopy) == sdstorage::FileStatus::OK) {
    Serial.println(F("DTO loaded!"));
    Serial.println(configCopy.get("deviceName"));  // Should print "SensorA"
    Serial.println(configCopy.get("threshold"));   // Should print "42"
}
```

**Checking for Existence and Deletion:** You can check if a given record (file) exists using `exists(filename)` and remove a record with `erase(filename)`:

```cpp
if (sdStorage.exists(filename)) {
    sdStorage.erase(filename);
    Serial.println(F("Record deleted."));
}
```

**Starting from an empty root:** `purge()` deletes everything under the root directory except `~LOST`, then recreates SDStorage's working directories. It's meant for test suites that need a known starting state; call it after `begin()`, with no transaction open. Give such a suite its own root directory so it never purges real data:

```cpp
if (!sdStorage.begin() || !sdStorage.purge()) {
    Serial.println(F("Couldn't prepare the test root"));
}
```

**The card's identity:** `readCardCid(cid)` fills `cid`, `SDStorage::CID_SIZE` (16) bytes, with the card's CID register: a manufacturer id, a product name and revision, a serial number and a date, written once by the card's maker, manufacturer id first. The maker means it to be unique to the card, and formatting doesn't change it. It returns `false`, leaving `cid` as it was, for `nullptr`, before `begin()`, or on a card error.

For more details on basic save/load usage, see the [`basic` example](/examples/basic/basic.ino).

## Using Indexes

In addition to record storage and retrieval, SDStorage allows you to create indexes on your data, which function like a simple database index or key-value store for quick lookups. An index maps string keys to string values of your choosing. In typical use, you might use an index to map a field in your DTO (like an ID or searchable name) to the filename of the record containing that DTO.

**Creating an Index:** To use indexes, first define an `Index` object with a name. The name uniquely identifies the index and is also used as a filename under the hood, so must adhere to FAT16 naming rules (except with no file extension):

```cpp
#include <Index.h>

sdstorage::Index idIndex(F("id_idx"));  // create an index named "id_idx"
```

Here we use `F("...")` to place the index name in `PROGMEM` (flash) to save RAM. You could also use a regular string. Defining an index does not create or populate storage—it simply declares that the index exists.

**Index Entries:** To add or update an entry in the index, use `idxUpsert(...)`. For example, if you were indexing device records by ID:

```cpp
sdstorage::IndexEntry entry(F("1234"), F("devices/a_device.dat")); // deviceId, filename
if (sdStorage.idxUpsert(idIndex, &entry)) {
    Serial.println(F("Index updated"));
} else {
    Serial.println(F("Index update failed"));
}
```

**Index Lookup:** To retrieve the value for a given key, use `idxLookup(...)`:

```cpp
char valueBuffer[32];
if (sdStorage.idxLookup(idIndex, "1234", valueBuffer, sizeof(valueBuffer))) {
    Serial.print(F("Record for 1234 is: "));
    Serial.println(valueBuffer);  // e.g., prints "devices/a_device.dat"
}
```

**Existence, Renaming and Removing Keys**:
- `idxHasKey(index, key)` returns `true` if the given key exists in the index.
- `idxRemove(index, key)` deletes the entry for that key from the index.
- `idxRename(index, oldKey, newKey)` allows you to change the key for an entry (the new key cannot already exist).

Example:

```cpp
if (sdStorage.idxHasKey(idIndex, "12345")) {
    sdStorage.idxRemove(idIndex, "12345");
    Serial.println(F("Removed index entry for 12345."));
}
```

**Under the Hood:** Index files are kept sorted by key on the SD card. A lookup or prefix search binary-searches the file to near its key, then scans in ascending order from there, so a lookup takes O(log n) time in O(1) memory (a prefix search also reads each matching key). A write rewrites the file, so it takes O(n) time. You can have multiple indexes for different keys (for example, one index by device ID, another by device name, etc.). Each index is independent and identified by its name. For more details, see the [`index` example](/examples/index/index.ino).

## Prefix Searches for Autocomplete

In addition to exact lookups, SDStorage’s indexing system supports prefix search on keys. This is useful for implementing features like auto-complete or combo-boxes in user interfaces.

**Using Prefix Search:** To perform a prefix search, you’ll use `idxPrefixSearch(...)`. 

**Example:** Suppose your index contains keys for names: `{"alice" -> "file1", "albert" -> "file2", "bob" -> "file3", "bryan" -> "file4", ...}`. If you want to get suggestions for names beginning with "al":

```cpp
#include <Index.h>

sdstorage::Index nameIndex(F("name_idx"));

char prefix[] = "al";
sdstorage::SearchResults results(prefix);
if (sdStorage.idxPrefixSearch(nameIndex, &results)) {
    Serial.print(F("Number of results: "));
    Serial.println(results.matchCount);
    sdstorage::KeyValue* kv = &results.matchResult[0];
    if (!results.trieMode) {
      while (kv) {
        Serial.print(kv->key);
        Serial.print(": ");
        if (kv->value) {             // might be 'nullptr' for an empty value
          Serial.println(kv->value);
        } else {
          Serial.println();
        }
        kv = kv->next;
      }
    }
}
```

**Trie Mode:** If the number of matches is 10 or greater, SDStorage switches to trie mode. In trie mode, instead of returning all the matching keys, the `matchResult` field will be an array of next possible characters. Be sure to check if `trieMode` is `true` before processing search results. 

For more details, see the [`search` example](/examples/search/search.ino). That sketch populates an index with sample data and demonstrates two scenarios: one where the prefix is specific enough to get a full list of results, and another where the prefix is broad (many results) triggering the trie mode behavior. The example shows how to handle both cases in your code.

## Using Sequences

SDStorage can also manage named, persistent counters called sequences. A sequence just tracks a `uint64_t` value on the SD card; a common use is generating unique, incrementing IDs for filenames or record keys.

**Creating a Sequence:** Like an `Index`, a `Sequence` is defined with a name, which is also used as a filename under the hood (FAT16 rules apply, no extension):

```cpp
#include <Sequence.h>

sdstorage::Sequence mySeq(F("my_seq"));  // create a sequence named "my_seq"
```

Defining a `Sequence` does not create or populate storage — it simply declares that the sequence exists. A `Sequence` must be advanced with `seqNext(...)` (or given an explicit starting point with `seqInit(...)`, below) at least once before `seqCurrent(...)` can be called on it — reading a sequence that has never been touched is a usage error, not a legitimate "starts at 0" state.

**Reading and Incrementing:** `seqNext(...)` increments the value, persists it, and returns the new value — calling it on a brand-new sequence is exactly how a sequence gets created, and its first call always returns `1`. `seqCurrent(...)` returns the current value without changing it, but only once the sequence has been advanced at least once:

```cpp
uint64_t id = sdStorage.seqNext(mySeq);  // 1 the first time, 2 the next, ...
Serial.println(id);

uint64_t sameId = sdStorage.seqCurrent(mySeq);  // does not increment; valid now that seqNext() has run
```

`seqNext(...)` never returns `0` on success — a successful call always returns a value of `1` or greater. A `0` return always means something failed, but not every failure invokes the `errFunction` you passed to the `SDStorage` constructor: it's invoked when the sequence reached `UINT64_MAX` and would have wrapped back to `0`, or — for `seqCurrent(...)` specifically — when the sequence has never been advanced or initialized. Other `0`-returning failures — e.g. a damaged or unreadable sequence file (see `seqCheck(...)`), an invalid sequence filename, or a sequence that isn't part of the transaction it was given — fail without invoking `errFunction`.

**Setting an Initial Value:** If a sequence needs to start somewhere other than `1` (for example, importing IDs from existing data), use `seqInit(...)` to explicitly set its starting value before ever calling `seqNext(...)` or `seqCurrent(...)`:

```cpp
sdstorage::Sequence importedSeq(F("imported"));
if (sdStorage.seqInit(importedSeq, 1000)) {
    uint64_t nextId = sdStorage.seqNext(importedSeq);  // 1001
}
```

The initial value must be `1` or greater — passing `0` invokes `errFunction` and returns `false`, since `0` is reserved throughout this API to mean "never initialized."

**Converting to a String:** If you need the sequence's value as a filename-safe string rather than a raw integer, pass a conversion function shaped like `bool (*)(uint64_t value, char* out)`:

```cpp
// avr-libc's sprintf has no 64-bit conversion, so a real converter for
// the full uint64_t range needs a manual implementation (see
// SDStorageStrings::uint64ToString, or a compact base-N FAT16-safe
// encoder for something more compact). This one truncates to 32 bits -
// fine for a demo, not for a sequence expected to run past ~4 billion.
bool toDecimal(uint64_t value, char* out) {
    return sprintf(out, "%lu", (unsigned long)value) > 0;
}

char filename[21];
if (sdStorage.seqNext(mySeq, filename, toDecimal)) {
    Serial.println(filename);  // e.g., "1"
}
```

The buffer must be sized by the caller for whatever the conversion function needs — a full 64-bit decimal encoder needs up to 21 bytes, but a more compact base-N encoder could need far fewer.

**Sequences and Transactions:** A `Sequence` can be included in a transaction exactly like a file or an `Index`, so you can generate an ID and save a file named with it as one atomic unit:

```cpp
Transaction* txn = sdStorage.beginTxn(mySeq, "somefile.dat");
if (txn) {
    uint64_t id = sdStorage.seqNext(mySeq, txn);
    if (id != 0 && sdStorage.save("somefile.dat", &someDto, txn)) {
        sdStorage.commitTxn(txn);
    } else {
        sdStorage.abortTxn(txn);  // e.g. a damaged sequence (see seqCheck())
    }
}
```

**Naming a File After the Next Value:** A transaction covers only what was passed to `beginTxn(...)`, so a file named after the id `seqNext(...)` will return must be named before the transaction begins. `seqPeekNext(...)` returns that value (`1` for a sequence that has never been written) without advancing the sequence:

```cpp
char id[21];
if (sdStorage.seqPeekNext(mySeq, id, toDecimal)) {
    char filename[26];
    sprintf(filename, "%s.dat", id);
    Transaction* txn = sdStorage.beginTxn(mySeq, filename);
    if (txn) {
        sdStorage.seqNext(mySeq, txn);  // returns the peeked value
        sdStorage.save(filename, &someDto, txn);
        sdStorage.commitTxn(txn);
    }
}
```

`seqPeekNext(...)` reads the committed value, so it doesn't count a value `seqNext(...)` staged in a transaction that's still open. It fails like `seqNext(...)`, invoking `errFunction` for a sequence at `UINT64_MAX`.

For more details, see the [`sequence` example](/examples/sequence/sequence.ino).

## Transactions: Atomic Updates

`SDStorage` can perform atomic updates (all succeeding or all failing) of multiple files, indexes, and/or sequences with transactions. If power is lost during a write operation, `begin()` completes the transaction on restart if it was committed, or aborts and cleans up, leaving everything unchanged. A commit that fails part way while running is left for the next `begin()` to finish, and each of its steps is retried first. After a commit fails, `errFunction` is called, and `beginTxn()` (and every write) fails until `begin()` runs again, so no later save can be overwritten when that commit is finished. Even if you don’t use transactions explicitly, SDStorage wraps each individual write in an implicit transaction, allowing recovery from partial writes on restart.

You can have multiple transactions at the same time, but they do not nest. Also, they cannot include any of the same files, indexes, or sequences. Trying to begin a transaction with a file, index, or sequence that is already part of another transaction will cause the system to hang.

Currently, only one index operation can be performed per index within a transaction.

**Beginning a Transaction:** To start a transaction, call `sdStorage.beginTxn(...)` passing all the filenames, `Index`es, and `Sequence`s you plan to change. This returns a `Transaction*` that you will need to pass to any write operations you want to be part of the transaction:

```cpp
const char* filename = "config1.dat";
Index myIdx("my_index");

Transaction* txn = sdStorage.beginTxn(filename, myIdx); // can pass any number of filenames & indexes

if (txn) { // txn is nullptr if beginTxn fails

    sdStorage.save(filename, &configDto, txn);

    IndexEntry entry("123", "config1.dat"); 
    sdStorage.idxUpsert(myIdx, &entry, txn);

    if (!sdStorage.commitTxn(txn)) {
        Serial.println(F("Transaction commit failed, changes not applied"));
    } else {
        Serial.println(F("Transaction committed successfully!"));
    }

}
```

In this example, we start a transaction, then call save and idxUpsert including the `Transaction*`. When `commitTxn(txn)` is called, all the changes are applied in one go.

> IMPORTANT: If you forget to pass the `Transaction*` to a write operation, the system will hang because
> the file or index is locked by your explicit transaction, but the write operation also tries to lock it to
> an implicit transaction. If the file or index was NOT part of your explicit transaction, then the write
> operation will happen immediately, not as part of your transaction.

## Simple Text Files

For small text files, such as a setting, `getSimpleSDStorage()` returns a `SimpleSDStorage` that reads and writes whole files under the root directory:

```cpp
SimpleSDStorage* simple = sdStorage.getSimpleSDStorage();

simple->write(F("setting.txt"), "dark");  // replaces the file's contents
simple->write(F("ui/theme.txt"), "dark"); // creates the ui directory if it's missing

char buffer[16];
if (!simple->read(F("setting.txt"), buffer, sizeof(buffer))) {
    // the file is missing, couldn't be read, fails its checksum, or
    // doesn't fit in buffer, and buffer is left empty
}
```

`write(...)` creates any directories in the file's name that don't exist yet; each must be a valid FAT16 name. Each write is its own transaction, so the old file stays whole until the new one is on the card, and a write that a reset interrupts is finished or rolled back by the next `begin()`. That costs a commit: on an ATmega2560, with the SD card it was measured on, a short write took about 360 ms, where writing the file in place took about 55 ms. A failed write's commit blocks every write until `begin()` runs again, as any failed commit does. Don't use it on files that `SDStorage`'s other operations write: like `beginTxn()`, a write to a file that an open transaction holds hangs.
