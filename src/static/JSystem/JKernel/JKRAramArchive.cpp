#include <dolphin/os/OSCache.h>
#include <string.h>

#include "JSystem/JKernel/JKRAram.h"
#include "JSystem/JKernel/JKRArchive.h"
#include "JSystem/JKernel/JKRDecomp.h"
#include "JSystem/JKernel/JKRDvdAramRipper.h"
#include "JSystem/JKernel/JKRDvdRipper.h"
#include "JSystem/JSystem.h"
#include "JSystem/JUtility/JUTAssertion.h"

#ifndef GAMECUBE
#include <dolphin/os/OSHostEndian.h>

namespace {

// RARC metadata is a fixed big-endian wire format.  Do not map these records
// onto JKRArchive's native structures: SDIFileEntry contains a pointer and is
// therefore 24 bytes on a 64-bit host instead of the 20-byte disc record.
struct HostRarcHeaderWire {
    u8 signature[4];
    u8 fileLength[4];
    u8 headerLength[4];
    u8 fileDataOffset[4];
    u8 fileDataLength[4];
    u8 reserved[12];
};

struct HostRarcInfoWire {
    u8 numNodes[4];
    u8 nodeOffset[4];
    u8 numFileEntries[4];
    u8 fileEntryOffset[4];
    u8 stringTableLength[4];
    u8 stringTableOffset[4];
    u8 nextFreeFileID[2];
    u8 isSyncIDs;
    u8 reserved[5];
};

struct HostRarcDirectoryWire {
    u8 type[4];
    u8 nameOffset[4];
    u8 nameHash[2];
    u8 numEntries[2];
    u8 firstEntryIndex[4];
};

struct HostRarcFileWire {
    u8 fileID[2];
    u8 nameHash[2];
    u8 flagsAndNameOffset[4];
    u8 dataOffset[4];
    u8 dataSize[4];
    u8 cachedData[4];
};

static_assert(sizeof(HostRarcHeaderWire) == 32, "RARC header wire size");
static_assert(sizeof(HostRarcInfoWire) == 32, "RARC info wire size");
static_assert(sizeof(HostRarcDirectoryWire) == 16, "RARC directory wire size");
static_assert(sizeof(HostRarcFileWire) == 20, "RARC file entry wire size");

struct HostRarcLayout {
    u32 fileLength;
    u32 infoLength;
    u32 dataLength;
    u32 numNodes;
    u32 nodeOffset;
    u32 numFileEntries;
    u32 fileEntryOffset;
    u32 stringTableLength;
    u32 stringTableOffset;
};

bool hostRarcRangeIsValid(u32 offset, u64 length, u32 totalLength) {
    return offset <= totalLength && length <= (u64)(totalLength - offset);
}

bool hostRarcRangesOverlap(u32 firstOffset, u64 firstLength, u32 secondOffset, u64 secondLength) {
    const u64 firstEnd = (u64)firstOffset + firstLength;
    const u64 secondEnd = (u64)secondOffset + secondLength;
    return (u64)firstOffset < secondEnd && (u64)secondOffset < firstEnd;
}

bool hostRarcStringIsValid(const u8* stringTable, u32 stringTableLength, u32 offset) {
    if (offset >= stringTableLength) {
        return false;
    }
    return memchr(stringTable + offset, '\0', stringTableLength - offset) != nullptr;
}

bool hostRarcAlign32(u64 size, u32* alignedSize) {
    const u64 result = (size + 31) & ~(u64)31;
    if (result > 0xffffffffULL) {
        return false;
    }
    *alignedSize = (u32)result;
    return true;
}

bool hostRarcGetArchiveLength(JKRDvdFile* file, int compression, u32* archiveLength) {
    if (compression == JKRCOMPRESSION_NONE) {
        *archiveLength = file->getFileSize();
        return true;
    }

    alignas(32) u8 compressionHeader[32] = {};
    if (file->getFileSize() < sizeof(compressionHeader) ||
        DVDReadPrio(file->getFileInfo(), compressionHeader, sizeof(compressionHeader), 0, 2) !=
            sizeof(compressionHeader) ||
        JKRCheckCompressed(compressionHeader) == JKRCOMPRESSION_NONE) {
        return false;
    }
    *archiveLength = JKRDecompExpandSize(compressionHeader);
    return *archiveLength != 0;
}

const char* hostRarcParseHeader(const HostRarcHeaderWire* header, HostRarcLayout* layout) {
    if (memcmp(header->signature, "RARC", 4) != 0) {
        return "bad signature";
    }

    const u32 headerLength = OSReadBigEndian32(header->headerLength);
    layout->fileLength = OSReadBigEndian32(header->fileLength);
    layout->infoLength = OSReadBigEndian32(header->fileDataOffset);
    layout->dataLength = OSReadBigEndian32(header->fileDataLength);

    if (headerLength != sizeof(HostRarcHeaderWire)) {
        return "unsupported header length";
    }
    if (layout->fileLength < headerLength ||
        layout->infoLength > layout->fileLength - headerLength) {
        return "metadata lies outside the archive";
    }
    const u32 dataOffset = headerLength + layout->infoLength;
    if (layout->dataLength > layout->fileLength - dataOffset) {
        return "data lies outside the archive";
    }
    if (layout->infoLength < sizeof(HostRarcInfoWire)) {
        return "metadata header is truncated";
    }
    return nullptr;
}

const char* hostRarcParseInfo(const u8* rawInfo, HostRarcLayout* layout) {
    const HostRarcInfoWire* info = reinterpret_cast<const HostRarcInfoWire*>(rawInfo);
    layout->numNodes = OSReadBigEndian32(info->numNodes);
    layout->nodeOffset = OSReadBigEndian32(info->nodeOffset);
    layout->numFileEntries = OSReadBigEndian32(info->numFileEntries);
    layout->fileEntryOffset = OSReadBigEndian32(info->fileEntryOffset);
    layout->stringTableLength = OSReadBigEndian32(info->stringTableLength);
    layout->stringTableOffset = OSReadBigEndian32(info->stringTableOffset);

    if (layout->numNodes == 0 || layout->numFileEntries == 0 || layout->stringTableLength == 0) {
        return "required metadata table is empty";
    }

    const u64 nodeBytes = (u64)layout->numNodes * sizeof(HostRarcDirectoryWire);
    const u64 fileBytes = (u64)layout->numFileEntries * sizeof(HostRarcFileWire);
    if (!hostRarcRangeIsValid(layout->nodeOffset, nodeBytes, layout->infoLength) ||
        !hostRarcRangeIsValid(layout->fileEntryOffset, fileBytes, layout->infoLength) ||
        !hostRarcRangeIsValid(layout->stringTableOffset, layout->stringTableLength, layout->infoLength)) {
        return "metadata table lies outside the metadata block";
    }

    const u32 infoHeaderSize = sizeof(HostRarcInfoWire);
    if (hostRarcRangesOverlap(0, infoHeaderSize, layout->nodeOffset, nodeBytes) ||
        hostRarcRangesOverlap(0, infoHeaderSize, layout->fileEntryOffset, fileBytes) ||
        hostRarcRangesOverlap(0, infoHeaderSize, layout->stringTableOffset, layout->stringTableLength) ||
        hostRarcRangesOverlap(layout->nodeOffset, nodeBytes, layout->fileEntryOffset, fileBytes) ||
        hostRarcRangesOverlap(layout->nodeOffset, nodeBytes, layout->stringTableOffset,
                              layout->stringTableLength) ||
        hostRarcRangesOverlap(layout->fileEntryOffset, fileBytes, layout->stringTableOffset,
                              layout->stringTableLength)) {
        return "metadata tables overlap";
    }

    const HostRarcDirectoryWire* rawDirectories =
        reinterpret_cast<const HostRarcDirectoryWire*>(rawInfo + layout->nodeOffset);
    const HostRarcFileWire* rawFiles =
        reinterpret_cast<const HostRarcFileWire*>(rawInfo + layout->fileEntryOffset);
    const u8* stringTable = rawInfo + layout->stringTableOffset;

    for (u32 i = 0; i < layout->numNodes; ++i) {
        const u32 nameOffset = OSReadBigEndian32(rawDirectories[i].nameOffset);
        const u32 firstEntry = OSReadBigEndian32(rawDirectories[i].firstEntryIndex);
        const u32 numEntries = OSReadBigEndian16(rawDirectories[i].numEntries);
        if (!hostRarcStringIsValid(stringTable, layout->stringTableLength, nameOffset)) {
            return "directory name lies outside the string table";
        }
        if (firstEntry > layout->numFileEntries ||
            numEntries > layout->numFileEntries - firstEntry) {
            return "directory entries lie outside the file table";
        }
    }

    for (u32 i = 0; i < layout->numFileEntries; ++i) {
        const u32 flag = OSReadBigEndian32(rawFiles[i].flagsAndNameOffset);
        const u32 nameOffset = flag & 0x00ffffff;
        const u32 dataOffset = OSReadBigEndian32(rawFiles[i].dataOffset);
        const u32 dataSize = OSReadBigEndian32(rawFiles[i].dataSize);
        if (!hostRarcStringIsValid(stringTable, layout->stringTableLength, nameOffset)) {
            return "file name lies outside the string table";
        }
        if ((flag >> 24) & 0x02) {
            // The root's parent entry uses 0xffffffff as the conventional
            // no-parent sentinel; every other directory target is a node ID.
            if (dataOffset != 0xffffffff && dataOffset >= layout->numNodes) {
                return "directory entry references an invalid node";
            }
        } else if (!hostRarcRangeIsValid(dataOffset, dataSize, layout->dataLength)) {
            return "file payload lies outside the data block";
        }
    }

    return nullptr;
}

} // namespace
#endif

JKRAramArchive::JKRAramArchive() : JKRArchive() {
}

JKRAramArchive::JKRAramArchive(s32 entryNum, EMountDirection mountDirection) : JKRArchive(entryNum, MOUNT_ARAM) {
    mMountDirection = mountDirection;
    if (!open(entryNum)) {
        return;
    } else {
        mVolumeType = 'RARC';
        mVolumeName = &mStrTable[mDirectories->mOffset];
        sVolumeList.prepend(&mFileLoaderLink);
        mIsMounted = true;
    }
}

JKRAramArchive::~JKRAramArchive() {
    if (mIsMounted == true) {
        if (mArcInfoBlock) {
            SDIFileEntry* fileEntries = mFileEntries;
            for (int i = 0; i < mArcInfoBlock->num_file_entries; i++) {
                if (fileEntries->mData != nullptr) {
                    JKRFreeToHeap(mHeap, fileEntries->mData);
                }
                fileEntries++;
            }
            JKRFreeToHeap(mHeap, mArcInfoBlock);
            mArcInfoBlock = nullptr;
        }

        if (mDvdFile) {
            delete mDvdFile;
        }
        if (mBlock) {
            delete mBlock;
        }

        sVolumeList.remove(&mFileLoaderLink);
        mIsMounted = false;
    }
}

void JKRAramArchive::fixedInit(s32 entryNum, EMountDirection direction) {
    mIsMounted = false;
    mMountDirection = direction;
    mMountMode = 2;
    mMountCount = 1;
    _54 = 2;
    mHeap = JKRGetCurrentHeap();
    mEntryNum = entryNum;

    if (sCurrentVolume)
        return;
    sCurrentVolume = this;
    sCurrentDirID = 0;
}

bool JKRAramArchive::mountFixed(s32 entryNum, EMountDirection direction) {
    if (entryNum < 0)
        return false;

    if (check_mount_already(entryNum))
        return false;

    fixedInit(entryNum, direction);
    if (open(entryNum) == false) {
        return false;
    }

    mVolumeType = 'RARC';
    mVolumeName = &mStrTable[mDirectories->mOffset];
    sVolumeList.prepend(&mFileLoaderLink);
    mIsMounted = true;
    return true;
}

bool JKRAramArchive::mountFixed(const char* path, EMountDirection direction) {
    s32 entrynum = DVDConvertPathToEntrynum((char*)path);
    return mountFixed(entrynum, direction);
}

void JKRAramArchive::unmountFixed() {
    if (sCurrentVolume == this)
        sCurrentVolume = nullptr;

    if (mArcInfoBlock) {
        SDIFileEntry* fileEntries = mFileEntries;
        for (int i = 0; i < mArcInfoBlock->num_file_entries; i++) {
            if (fileEntries->mData != nullptr) {
                JKRFreeToHeap(mHeap, fileEntries->mData);
            }
            fileEntries++;
        }
        JKRFreeToHeap(mHeap, mArcInfoBlock);
        mArcInfoBlock = nullptr;
    }

    if (mDvdFile)
        delete mDvdFile;

    if (mBlock)
        delete mBlock;

    sVolumeList.remove(&mFileLoaderLink);
    mIsMounted = false;
}

#if DEBUG
CW_FORCE_STRINGS(JKRAramArchive_cpp, __FILE__, "isMounted()", "mMountCount == 1")
#endif

bool JKRAramArchive::open(long entryNum) {
    mArcInfoBlock = nullptr;
    mDirectories = nullptr;
    mFileEntries = nullptr;
    mStrTable = nullptr;
    mBlock = nullptr;

#ifdef GAMECUBE
    mDvdFile = new (JKRGetSystemHeap(), mMountDirection == MOUNT_DIRECTION_HEAD ? 4 : -4) JKRDvdFile(entryNum);
    if (mDvdFile == nullptr) {
        mMountMode = 0;
        return 0;
    }

    // NOTE: a different struct is used here for sure, unfortunately i can't get
    // any hits on this address, so gonna leave it like this for now
    SArcHeader* mem = (SArcHeader*)JKRAllocFromSysHeap(32, -32);
    if (mem == nullptr) {
        mMountMode = 0;
    } else {
        JKRDvdToMainRam(entryNum, (u8*)mem, EXPAND_SWITCH_DECOMPRESS, 32, nullptr, JKRDvdRipper::ALLOC_DIR_TOP, 0,
                        &mCompression);
        int alignment = mMountDirection == MOUNT_DIRECTION_HEAD ? 32 : -32;
        u32 alignedSize = ALIGN_NEXT(mem->file_data_offset, 32);
        mArcInfoBlock = (SArcDataInfo*)JKRAllocFromHeap(mHeap, alignedSize, alignment);
        if (mArcInfoBlock == nullptr) {
            mMountMode = 0;
        } else {
            JKRDvdToMainRam(entryNum, (u8*)mArcInfoBlock, EXPAND_SWITCH_DECOMPRESS, alignedSize, nullptr,
                            JKRDvdRipper::ALLOC_DIR_TOP, 32, nullptr);

            mDirectories = (SDIDirEntry*)((u8*)mArcInfoBlock + mArcInfoBlock->node_offset);
            mFileEntries = (SDIFileEntry*)((u8*)mArcInfoBlock + mArcInfoBlock->file_entry_offset);
            mStrTable = (const char*)((u8*)mArcInfoBlock + mArcInfoBlock->string_table_offset);

            u32 aramSize = ALIGN_NEXT(mem->file_data_length, 32);
            mBlock = JKRAllocFromAram(aramSize,
                                      mMountDirection == MOUNT_DIRECTION_HEAD ? JKRAramHeap::Head : JKRAramHeap::Tail);
            if (mBlock == nullptr) {
                mMountMode = 0;
            } else {
                JKRDvdToAram(entryNum, mBlock->getAddress(), EXPAND_SWITCH_DECOMPRESS,
                             mem->header_length + mem->file_data_offset, 0);
            }
        }
    }
cleanup:
    if (mem != nullptr) {
        JKRFreeToSysHeap(mem);
    }
    if (mMountMode == 0) {
        JREPORTF(":::[%s: %d] Cannot alloc memory\n", __FILE__,
                 415); // TODO: macro
    }
    return mMountMode != 0;
#else
    mDvdFile = nullptr;
    HostRarcHeaderWire* header = nullptr;
    u8* rawInfo = nullptr;
    const char* failure = nullptr;
    bool success = false;
    HostRarcLayout layout = {};

    do {
        mDvdFile = new JKRDvdFile(entryNum);
        if (mDvdFile == nullptr || !mDvdFile->isAvailable()) {
            failure = "DVD entry could not be opened";
            break;
        }

        header = reinterpret_cast<HostRarcHeaderWire*>(
            JKRAllocFromSysHeap(sizeof(HostRarcHeaderWire), -32));
        if (header == nullptr) {
            failure = "header allocation failed";
            break;
        }
        if (JKRDvdToMainRam(entryNum, reinterpret_cast<u8*>(header), EXPAND_SWITCH_DECOMPRESS,
                            sizeof(HostRarcHeaderWire), nullptr, JKRDvdRipper::ALLOC_DIR_TOP, 0,
                            &mCompression) == nullptr) {
            failure = "header read failed";
            break;
        }
        failure = hostRarcParseHeader(header, &layout);
        if (failure != nullptr) {
            break;
        }
        u32 archiveLength = 0;
        if (!hostRarcGetArchiveLength(mDvdFile, mCompression, &archiveLength) ||
            archiveLength != layout.fileLength) {
            failure = "archive length does not match the RARC header";
            break;
        }

        u32 rawInfoSize = 0;
        if (!hostRarcAlign32(layout.infoLength, &rawInfoSize)) {
            failure = "metadata size overflows the host loader";
            break;
        }
        rawInfo = reinterpret_cast<u8*>(JKRAllocFromSysHeap(rawInfoSize, -32));
        if (rawInfo == nullptr) {
            failure = "metadata allocation failed";
            break;
        }
        if (JKRDvdToMainRam(entryNum, rawInfo, EXPAND_SWITCH_DECOMPRESS, rawInfoSize, nullptr,
                            JKRDvdRipper::ALLOC_DIR_TOP, sizeof(HostRarcHeaderWire), nullptr) == nullptr) {
            failure = "metadata read failed";
            break;
        }
        failure = hostRarcParseInfo(rawInfo, &layout);
        if (failure != nullptr) {
            break;
        }

        const u64 hostNodeOffset64 = sizeof(SArcDataInfo);
        const u64 hostFileOffset64 = hostNodeOffset64 +
            (u64)layout.numNodes * sizeof(SDIDirEntry);
        const u64 hostStringOffset64 = hostFileOffset64 +
            (u64)layout.numFileEntries * sizeof(SDIFileEntry);
        const u64 hostInfoLength64 = hostStringOffset64 + layout.stringTableLength;
        u32 hostInfoSize = 0;
        if (hostNodeOffset64 > 0xffffffffULL || hostFileOffset64 > 0xffffffffULL ||
            hostStringOffset64 > 0xffffffffULL || !hostRarcAlign32(hostInfoLength64, &hostInfoSize)) {
            failure = "native metadata size overflows the host loader";
            break;
        }

        const u32 hostNodeOffset = (u32)hostNodeOffset64;
        const u32 hostFileOffset = (u32)hostFileOffset64;
        const u32 hostStringOffset = (u32)hostStringOffset64;
        const int alignment = mMountDirection == MOUNT_DIRECTION_HEAD ? 32 : -32;
        mArcInfoBlock = reinterpret_cast<SArcDataInfo*>(
            JKRAllocFromHeap(mHeap, hostInfoSize, alignment));
        if (mArcInfoBlock == nullptr) {
            failure = "native metadata allocation failed";
            break;
        }
        memset(mArcInfoBlock, 0, hostInfoSize);

        const HostRarcInfoWire* rawInfoHeader = reinterpret_cast<const HostRarcInfoWire*>(rawInfo);
        mArcInfoBlock->num_nodes = layout.numNodes;
        mArcInfoBlock->node_offset = hostNodeOffset;
        mArcInfoBlock->num_file_entries = layout.numFileEntries;
        mArcInfoBlock->file_entry_offset = hostFileOffset;
        mArcInfoBlock->string_table_length = layout.stringTableLength;
        mArcInfoBlock->string_table_offset = hostStringOffset;
        mArcInfoBlock->nextFreeFileID = OSReadBigEndian16(rawInfoHeader->nextFreeFileID);
        mArcInfoBlock->isSyncIDs = rawInfoHeader->isSyncIDs != 0;
        memcpy(mArcInfoBlock->_1B, rawInfoHeader->reserved, sizeof(mArcInfoBlock->_1B));

        mDirectories = reinterpret_cast<SDIDirEntry*>(
            reinterpret_cast<u8*>(mArcInfoBlock) + hostNodeOffset);
        mFileEntries = reinterpret_cast<SDIFileEntry*>(
            reinterpret_cast<u8*>(mArcInfoBlock) + hostFileOffset);
        mStrTable = reinterpret_cast<const char*>(
            reinterpret_cast<u8*>(mArcInfoBlock) + hostStringOffset);

        const HostRarcDirectoryWire* rawDirectories =
            reinterpret_cast<const HostRarcDirectoryWire*>(rawInfo + layout.nodeOffset);
        for (u32 i = 0; i < layout.numNodes; ++i) {
            mDirectories[i].mType = OSReadBigEndian32(rawDirectories[i].type);
            mDirectories[i].mOffset = OSReadBigEndian32(rawDirectories[i].nameOffset);
            mDirectories[i]._08 = OSReadBigEndian16(rawDirectories[i].nameHash);
            mDirectories[i].mNum = OSReadBigEndian16(rawDirectories[i].numEntries);
            mDirectories[i].mFirstIdx = OSReadBigEndian32(rawDirectories[i].firstEntryIndex);
        }

        const HostRarcFileWire* rawFiles =
            reinterpret_cast<const HostRarcFileWire*>(rawInfo + layout.fileEntryOffset);
        for (u32 i = 0; i < layout.numFileEntries; ++i) {
            mFileEntries[i].mFileID = OSReadBigEndian16(rawFiles[i].fileID);
            mFileEntries[i].mHash = OSReadBigEndian16(rawFiles[i].nameHash);
            mFileEntries[i].mFlag = OSReadBigEndian32(rawFiles[i].flagsAndNameOffset);
            mFileEntries[i].mDataOffset = OSReadBigEndian32(rawFiles[i].dataOffset);
            mFileEntries[i].mSize = OSReadBigEndian32(rawFiles[i].dataSize);
            mFileEntries[i].mData = nullptr;
        }
        memcpy(const_cast<char*>(mStrTable), rawInfo + layout.stringTableOffset,
               layout.stringTableLength);

        u32 aramSize = 0;
        if (!hostRarcAlign32(layout.dataLength, &aramSize)) {
            failure = "ARAM data size overflows the host loader";
            break;
        }
        // Retain a valid base address for a metadata-only archive as well.
        if (aramSize == 0) {
            aramSize = 32;
        }
        mBlock = JKRAllocFromAram(
            aramSize,
            mMountDirection == MOUNT_DIRECTION_HEAD ? JKRAramHeap::Head : JKRAramHeap::Tail);
        if (mBlock == nullptr) {
            failure = "ARAM allocation failed";
            break;
        }

        const u32 payloadOffset = sizeof(HostRarcHeaderWire) + layout.infoLength;
        const u32 payloadEnd = payloadOffset + layout.dataLength;
        if (JKRDvdToAram(entryNum, mBlock->getAddress(), EXPAND_SWITCH_DECOMPRESS,
                         payloadOffset, payloadEnd) == nullptr) {
            failure = "archive payload transfer failed";
            break;
        }
        success = true;
    } while (false);

    if (rawInfo != nullptr) {
        JKRFreeToSysHeap(rawInfo);
    }
    if (header != nullptr) {
        JKRFreeToSysHeap(header);
    }

    if (!success) {
        if (mBlock != nullptr) {
            delete mBlock;
            mBlock = nullptr;
        }
        if (mArcInfoBlock != nullptr) {
            JKRFreeToHeap(mHeap, mArcInfoBlock);
            mArcInfoBlock = nullptr;
        }
        if (mDvdFile != nullptr) {
            delete mDvdFile;
            mDvdFile = nullptr;
        }
        mDirectories = nullptr;
        mFileEntries = nullptr;
        mStrTable = nullptr;
        mMountMode = UNKNOWN_MOUNT_MODE;
        if (sCurrentVolume == this) {
            sCurrentVolume = nullptr;
            sCurrentDirID = 0;
        }
        JREPORTF("Host RARC mount failed for entry %ld: %s\n", entryNum,
                 failure != nullptr ? failure : "unknown error");
    }
    return success;
#endif
}

void* JKRAramArchive::fetchResource(SDIFileEntry* fileEntry, u32* pSize) {
    JUT_ASSERT(isMounted());

    u32 sizeRef;
    u8* data;

    if (fileEntry->mData) {
        if (pSize)
            *pSize = fileEntry->mSize;
    } else {
        u32 addres = mBlock->getAddress();
        int compression = JKRConvertAttrToCompressionType(fileEntry->mFlag >> 0x18);
        u32 size =
            fetchResource_subroutine(fileEntry->mDataOffset + addres, fileEntry->mSize, mHeap, compression, &data);
        if (pSize)
            *pSize = size;
        fileEntry->mData = (void*)data;
    }

    return fileEntry->mData;
}

void* JKRAramArchive::fetchResource(void* data, u32 compressedSize, SDIFileEntry* fileEntry, u32* pSize,
                                    JKRExpandSwitch expandSwitch) {
    JUT_ASSERT(isMounted());
    u32 fileSize = fileEntry->mSize;
    if (fileSize > compressedSize) {
        fileSize = compressedSize;
    }
    if (fileEntry->mData) {
        JKRHeap::copyMemory(data, fileEntry->mData, fileSize);
    } else {
        int compression = JKRConvertAttrToCompressionType(fileEntry->mFlag >> 0x18);
        if (expandSwitch != EXPAND_SWITCH_DECOMPRESS)
            compression = 0;

        fileSize = fetchResource_subroutine(fileEntry->mDataOffset + mBlock->getAddress(), fileSize, (u8*)data,
                                            compressedSize, compression);
    }

    if (pSize != nullptr) {
        *pSize = fileSize;
    }
    return data;
}

u32 JKRAramArchive::getAramAddress_Entry(SDIFileEntry* fileEntry) {
    JUT_ASSERT(isMounted());

    if (fileEntry == nullptr) {
        return 0;
    }
    return fileEntry->mDataOffset + mBlock->getAddress();
}

u32 JKRAramArchive::getAramAddress(u32 type, const char* file) {
    SDIFileEntry* entry = findTypeResource(type, file);
    return getAramAddress_Entry(entry);
}

u32 JKRAramArchive::fetchResource_subroutine(u32 srcAram, u32 size, u8* data, u32 expandSize, int compression) {
    JUT_ASSERT((srcAram & 0x1f) == 0);

    u32 sizeRef;

    u32 alignedSize = ALIGN_NEXT(size, 32);
    u32 prevAlignedSize = ALIGN_PREV(expandSize, 32);
    switch (compression) {
        case JKRCOMPRESSION_NONE:
            if (alignedSize > prevAlignedSize) {
                alignedSize = prevAlignedSize;
            }
            JKRAramToMainRam(srcAram, data, alignedSize, EXPAND_SWITCH_DEFAULT, prevAlignedSize, nullptr, -1, &sizeRef);
            return sizeRef;
        case JKRCOMPRESSION_YAY0:
        case JKRCOMPRESSION_YAZ0:
            JKRAramToMainRam(srcAram, data, alignedSize, EXPAND_SWITCH_DECOMPRESS, prevAlignedSize, nullptr, -1,
                             &sizeRef);
            return sizeRef;
        default:
            JPANIC(550, ":::??? bad sequence\n");
            return 0;
    }
}

u32 JKRAramArchive::fetchResource_subroutine(u32 srcAram, u32 size, JKRHeap* heap, int compression, u8** pBuf) {
    u32 resSize;
    u32 alignedSize = ALIGN_NEXT(size, 32);

    u8* buffer;
    switch (compression) {
        case JKRCOMPRESSION_NONE:
            buffer = (u8*)JKRAllocFromHeap(heap, alignedSize, 32);
            JUT_ASSERT(buffer != 0);

            JKRAramToMainRam(srcAram, buffer, alignedSize, EXPAND_SWITCH_DEFAULT, alignedSize, nullptr, -1, nullptr);
            *pBuf = buffer;

            return size;
        case JKRCOMPRESSION_YAY0:
        case JKRCOMPRESSION_YAZ0:
            #ifndef GAMECUBE
            {
            #endif
            u8* header = (u8*)JKRAllocFromHeap(heap, 0x20, 0x20);
            JKRAramToMainRam(srcAram, header, 0x20, EXPAND_SWITCH_DEFAULT, 0, nullptr, -1, nullptr);
            u32 expandSize = JKRDecompExpandSize(header);
            JKRFreeToHeap(heap, header);
            expandSize = ALIGN_NEXT(expandSize, 32);
            buffer = (u8*)JKRAllocFromHeap(heap, expandSize, 0x20);
            JUT_ASSERT(buffer);

            JKRAramToMainRam(srcAram, buffer, alignedSize, EXPAND_SWITCH_DECOMPRESS, expandSize, heap, -1, &resSize);
            *pBuf = buffer;
            return resSize;
            #ifndef GAMECUBE
            }
            #endif
        default:
            JPANIC(605, ":::??? bad sequence\n");
            return 0;
    }
}
