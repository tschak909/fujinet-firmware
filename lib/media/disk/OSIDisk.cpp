#include "OSIDisk.h"

TrackGeometry OSIDisk::trackGeometry(uint16_t cylinder, uint8_t side) const
{
    if (cylinder >= _cylinders || side > 0)
        return {0, 0};
    return {OSI_BLOCKS_TRACK, OSI_BLOCK_SIZE, TrackEncoding::FM};
}

uint16_t OSIDisk::blockSize(uint32_t block) const
{
    return block < blockCount() ? OSI_BLOCK_SIZE : 0;
}

error_is_true OSIDisk::blockToOffset(uint32_t block, uint32_t &offset) const
{
    if (block >= blockCount())
        RETURN_ERROR_AS_TRUE();
    offset = block * OSI_BLOCK_SIZE;
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true OSIDisk::attach()
{
    if (!matchExtension(_path, extensions).has_value() || readSize().is_error() || _size == 0
        || _size % OSI_TRACK_SIZE)
        RETURN_ERROR_AS_TRUE();

    size_t cylinders = _size / OSI_TRACK_SIZE;
    if (cylinders > OSI_MAX_CYLINDERS)
        RETURN_ERROR_AS_TRUE();
    _cylinders = static_cast<uint16_t>(cylinders);
    RETURN_SUCCESS_AS_FALSE();
}

error_is_true OSIDisk::writeBlock(uint32_t block, const ByteBuffer &buffer)
{
    if (BlockMedia::writeBlock(block, buffer).is_error())
        RETURN_ERROR_AS_TRUE();
    RETURN_ERROR_IF(fnio::fflush(_fileh) != 0);
}
