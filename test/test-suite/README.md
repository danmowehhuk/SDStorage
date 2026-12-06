# Physical Device Test Suite

These tests are intended to be run on a real Arduino with an SD card attached to the
SPI bus. The SD chip select pin defaults to 53; override it with `SD_CS_PIN` (see
`test-suite.ino`).

The tests live in `HardwareTests.h`, shared with the AVR suite. This Arduino build
(`./build.sh -s` compiles it) is not run by the maintainer; the copy that runs on
hardware is `../test-suite-avr` (`./build.sh -c <pin>`).

The tests in this suite create, delete and update files and directories under the root
directory `/TESTROOT`, so ensure that directory does not already exist on the SD card.
