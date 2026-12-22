#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdio>
#include <vector>

#include "MediaFormats.h"
#include "OSIDisk.h"
#include "fujiHost.h"

// media.cpp's sibling-file helpers go through the host; these tests never reach them.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

namespace
{

// fnFile is std::FILE here; a name of its own so a parallel ctest run cannot collide.
#define OSI_TEST_FILE "osidisk_test.tmp"

uint8_t pattern(uint32_t block, uint32_t idx)
{
    return static_cast<uint8_t>(block * 11 + idx);
}

FILE *image_file(uint32_t tracks)
{
    FILE *file = std::fopen(OSI_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    std::vector<uint8_t> block(OSI_BLOCK_SIZE);
    for (uint32_t lba = 0; lba < tracks * OSI_BLOCKS_TRACK; lba++)
    {
        for (uint32_t idx = 0; idx < OSI_BLOCK_SIZE; idx++)
            block[idx] = pattern(lba, idx);
        REQUIRE(std::fwrite(block.data(), 1, block.size(), file) == block.size());
    }
    return file;
}

std::unique_ptr<OSIDisk> open_osi(const char *path, FILE *file, bool readOnly = false)
{
    return Media::open<OSIDisk>(path, file, nullptr, readOnly);
}

void remove_image(FILE *file)
{
    std::fclose(file);
    std::remove(OSI_TEST_FILE);
}

} // namespace

TEST_CASE("a .65d opens at any whole number of 2304-byte tracks up to 80")
{
    for (uint32_t tracks : {1u, 13u, 40u, 80u})
    {
        CAPTURE(tracks);
        FILE *file = image_file(tracks);
        CHECK(open_osi("os65d.65d", file) != nullptr);
        CHECK(open_osi("OS65D.65D", file) != nullptr);
        CHECK(open_osi("os65d.dsk", file) == nullptr);
        CHECK(open_osi("os65d.img", file) == nullptr);
        remove_image(file);
    }
    FILE *file = image_file(81);
    CHECK(open_osi("huge.65d", file) == nullptr);
    remove_image(file);

    // Not a whole number of tracks, or empty.
    file = std::fopen(OSI_TEST_FILE, "w+b");
    REQUIRE(file != nullptr);
    CHECK(open_osi("empty.65d", file) == nullptr);
    std::vector<uint8_t> partial(OSI_TRACK_SIZE + OSI_BLOCK_SIZE);
    REQUIRE(std::fwrite(partial.data(), 1, partial.size(), file) == partial.size());
    CHECK(open_osi("odd.65d", file) == nullptr);
    remove_image(file);
}

TEST_CASE("an OSI image is one side of nine 256-byte blocks a track")
{
    FILE *file = image_file(40);
    auto media = open_osi("os65d33.65d", file);
    REQUIRE(media != nullptr);
    CHECK(media->cylinderCount() == 40);
    CHECK(media->sideCount() == 1);
    CHECK(media->blockCount() == 360);

    TrackGeometry geometry = media->trackGeometry(39, 0);
    CHECK(geometry.sectorCount == OSI_BLOCKS_TRACK);
    CHECK(geometry.sectorSize == OSI_BLOCK_SIZE);
    CHECK(geometry.encoding == TrackEncoding::FM);
    CHECK(media->trackGeometry(40, 0).sectorCount == 0);
    CHECK(media->trackGeometry(0, 1).sectorCount == 0);
    remove_image(file);
}

TEST_CASE("OSI block N is 256 bytes at N * 256")
{
    FILE *file = image_file(40);
    auto media = open_osi("pico.65d", file, true);
    REQUIRE(media != nullptr);

    for (uint32_t block : {0u, 8u, 9u, 359u})
    {
        CAPTURE(block);
        ByteBuffer buffer;
        REQUIRE(media->readBlock(block, buffer).is_success());
        REQUIRE(buffer.size() == OSI_BLOCK_SIZE);
        CHECK(buffer[0] == pattern(block, 0));
        CHECK(buffer[255] == pattern(block, 255));
    }

    ByteBuffer buffer;
    CHECK(media->readBlock(360, buffer).is_error());
    CHECK(media->blockSize(360) == 0);
    remove_image(file);
}

TEST_CASE("an OSI write lands in place and is flushed; a read-only image refuses it")
{
    FILE *file = image_file(40);
    auto media = open_osi("work.65d", file);
    REQUIRE(media != nullptr);

    REQUIRE(media->writeBlock(118, ByteBuffer(OSI_BLOCK_SIZE, 0x76)).is_success());
    CHECK(media->writeBlock(360, ByteBuffer(OSI_BLOCK_SIZE, 0x76)).is_error());
    CHECK(media->writeBlock(119, ByteBuffer(128, 0x76)).is_error());

    FILE *check = std::fopen(OSI_TEST_FILE, "rb");
    REQUIRE(check != nullptr);
    std::vector<uint8_t> blocks(120 * OSI_BLOCK_SIZE);
    REQUIRE(std::fread(blocks.data(), 1, blocks.size(), check) == blocks.size());
    std::fclose(check);
    CHECK(blocks[118 * OSI_BLOCK_SIZE] == 0x76);
    CHECK(blocks[119 * OSI_BLOCK_SIZE - 1] == 0x76);
    CHECK(blocks[117 * OSI_BLOCK_SIZE] == pattern(117, 0));
    CHECK(blocks[119 * OSI_BLOCK_SIZE] == pattern(119, 0));
    media.reset();

    media = open_osi("work.65d", file, true);
    REQUIRE(media != nullptr);
    CHECK(media->isReadOnly());
    CHECK(media->writeBlock(0, ByteBuffer(OSI_BLOCK_SIZE, 0x76)).is_error());
    remove_image(file);
}

TEST_CASE("a .65d lists as an OSI image")
{
    using Formats = MediaFormats<0, MediaFormat<OSIDisk, 1>>;
    CHECK(Formats::entryType("os65d.65d") == 1);
    CHECK(Formats::entryType("OS65D.65D") == 1);
    CHECK(Formats::entryType("os65d.dsk") == 0);
}
