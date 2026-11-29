#ifndef _SDStorage_SimpleSDStorage_h
#define _SDStorage_SimpleSDStorage_h


#include "../hal/FlashStr.h"
#include "FileHelper.h"
#include "StorageProvider.h"
#include <stddef.h>

/*
 * Reads and writes small text files under SDStorage's root directory,
 * outside transactions. A write replaces the whole file in place, so losing
 * power part way through can leave it cut short or empty. Use it only for
 * data that can be lost, such as a setting with a default to fall back on,
 * and not on files that SDStorage's other operations write.
 *
 * Get it from SDStorage::getSimpleSDStorage(), after SDStorage::begin().
 */
class SimpleSDStorage {

  public:
    // Disable moving and copying
    SimpleSDStorage(SimpleSDStorage&& other) = delete;
    SimpleSDStorage& operator=(SimpleSDStorage&& other) = delete;
    SimpleSDStorage(const SimpleSDStorage&) = delete;
    SimpleSDStorage& operator=(const SimpleSDStorage&) = delete;

    // Reads a whole file as text.
    // Params:
    //   filename   - the file's name; the root directory is prepended if
    //                necessary
    //   buffer     - gets the file's text, null-terminated; empty if the
    //                read fails
    //   bufferSize - buffer's size, including room for the terminator
    //   testState  - the mock's state, in the test build
    // Returns true if the file was read, false if it doesn't exist, can't
    // be read, is a directory, or doesn't fit in buffer.
    bool read(const char* filename, char* buffer, size_t bufferSize, void* testState = nullptr);
    bool read(const FlashStr* filename, char* buffer, size_t bufferSize, void* testState = nullptr);

    // Replaces a file's contents with text, creating the file, and any
    // directories in its name, if they don't exist.
    // Params:
    //   filename  - the file's name, such as "dir/file.txt"; the root
    //               directory is prepended if necessary
    //   text      - the file's new contents
    //   testState - the mock's state, in the test build
    // Returns true if the text was written, false otherwise, including when
    // a directory name isn't a valid FAT16 name.
    bool write(const char* filename, const char* text, void* testState = nullptr);
    bool write(const FlashStr* filename, const char* text, void* testState = nullptr);

  private:
    FileHelper* _fileHelper;
    StorageProvider* _storageProvider;

    SimpleSDStorage(FileHelper* fileHelper, StorageProvider* storageProvider):
        _fileHelper(fileHelper), _storageProvider(storageProvider) {};

    bool read(FileHelper::Filename filename, char* buffer, size_t bufferSize, void* testState);
    bool write(FileHelper::Filename filename, const char* text, void* testState);

    // Creates each directory between the root and the file that doesn't
    // exist yet.
    // Params:
    //   resolvedFilename - the file's name from canonicalFilename(); restored
    //                      before this returns
    //   testState        - the mock's state, in the test build
    // Returns true if every directory exists, false if one couldn't be
    // made or its name isn't a valid FAT16 name.
    bool makeParentDirs(char* resolvedFilename, void* testState);

    friend class SDStorage;

};


#endif
