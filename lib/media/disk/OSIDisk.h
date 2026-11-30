#ifndef OSIDISK_H
#define OSIDISK_H

#include "BlockMedia.h"

class fujiHost;

constexpr uint16_t OSI_BLOCK_SIZE = 256;
constexpr uint8_t OSI_BLOCKS_TRACK = 9;
constexpr uint32_t OSI_TRACK_SIZE = OSI_BLOCK_SIZE * OSI_BLOCKS_TRACK;
constexpr uint16_t OSI_MAX_CYLINDERS = 80;

// An Ohio Scientific 5.25" image as WinOSI writes it: headerless tracks of the
// 2304 bytes the 610's ACIA reads from the index, with no gaps or timing. Each
// track goes out as nine 256-byte blocks; the card, not the image, knows where
// OS-65D's sectors fall.
class OSIDisk : public BlockMedia
{
public:
    static constexpr const char *extensions[] = {".65d"};

    OSIDisk(const std::string &path, fnFile *handle, fujiHost * /*host*/, bool readOnly)
        : BlockMedia(path, handle), _readOnly(readOnly) {}

    uint8_t sideCount() const override { return 1; }
    uint16_t cylinderCount() const override { return _cylinders; }
    TrackGeometry trackGeometry(uint16_t cylinder, uint8_t side) const override;
    uint32_t blockCount() const override { return (uint32_t)_cylinders * OSI_BLOCKS_TRACK; }
    uint16_t blockSize(uint32_t block) const override;

    // Flushed straight away, since the computer may be reset at any moment.
    error_is_true writeBlock(uint32_t block, const ByteBuffer &buffer) override;

    bool isReadOnly() const override { return _readOnly; }

protected:
    error_is_true attach() override;
    error_is_true blockToOffset(uint32_t block, uint32_t &offset) const override;

private:
    bool _readOnly;
    uint16_t _cylinders = 0;
};

#endif /* OSIDISK_H */
