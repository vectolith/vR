#include "psp_iso9660.h"
#include "psp_block_source.h"
#include "psp_file_block_source.h"

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

using namespace vr::psp;

namespace {
int failures = 0;
void expect(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; ++failures; }
}
void put16(std::vector<std::uint8_t>& b, std::size_t o, std::uint16_t v) {
    b[o] = static_cast<std::uint8_t>(v); b[o + 1] = static_cast<std::uint8_t>(v >> 8u);
    b[o + 2] = static_cast<std::uint8_t>(v >> 8u); b[o + 3] = static_cast<std::uint8_t>(v);
}
void put32(std::vector<std::uint8_t>& b, std::size_t o, std::uint32_t v) {
    for (unsigned i=0;i<4;++i) b[o+i]=static_cast<std::uint8_t>(v>>(i*8u));
    for (unsigned i=0;i<4;++i) b[o+4+i]=static_cast<std::uint8_t>(v>>((3u-i)*8u));
}
std::vector<std::uint8_t> record(std::uint32_t sector, std::uint32_t size,
                                 std::uint8_t flags, std::string name) {
    const auto name_length = name.size();
    const auto length = 33u + name_length + ((name_length % 2u) == 0u ? 1u : 0u);
    std::vector<std::uint8_t> r(length, 0);
    r[0] = static_cast<std::uint8_t>(length);
    put32(r, 2, sector); put32(r, 10, size); r[25] = flags;
    r[28] = 1; r[31] = 1; r[32] = static_cast<std::uint8_t>(name_length);
    for (std::size_t i=0;i<name_length;++i) r[33+i]=static_cast<std::uint8_t>(name[i]);
    return r;
}
void append(std::vector<std::uint8_t>& image, std::size_t sector,
            const std::vector<std::uint8_t>& bytes) {
    const auto offset = sector * PspIso9660Image::kSectorSize;
    for (std::size_t i=0;i<bytes.size();++i) image[offset+i]=bytes[i];
}
std::vector<std::uint8_t> directory(std::vector<std::vector<std::uint8_t>> records) {
    std::vector<std::uint8_t> out(PspIso9660Image::kSectorSize, 0);
    std::size_t cursor=0;
    for (const auto& r:records) {
        for (auto byte:r) out[cursor++]=byte;
    }
    return out;
}
std::vector<std::uint8_t> make_iso() {
    constexpr std::uint32_t sector_size=PspIso9660Image::kSectorSize;
    std::vector<std::uint8_t> image(32u*sector_size,0);
    const auto pvd=16u*sector_size;
    image[pvd]=1; image[pvd+1]='C'; image[pvd+2]='D'; image[pvd+3]='0';
    image[pvd+4]='0'; image[pvd+5]='1'; image[pvd+6]=1;
    put16(image,pvd+128,sector_size);
    auto root=record(20,sector_size,2,std::string(1,'\0'));
    for(std::size_t i=0;i<root.size();++i) image[pvd+156+i]=root[i];

    append(image,20,directory({
        record(20,sector_size,2,std::string(1,'\0')),
        record(20,sector_size,2,std::string(1,'\1')),
        record(21,sector_size,2,"PSP_GAME")
    }));
    append(image,21,directory({
        record(21,sector_size,2,std::string(1,'\0')),
        record(20,sector_size,2,std::string(1,'\1')),
        record(22,sector_size,2,"SYSDIR")
    }));
    append(image,22,directory({
        record(22,sector_size,2,std::string(1,'\0')),
        record(21,sector_size,2,std::string(1,'\1')),
        record(23,4,0,"EBOOT.BIN;1")
    }));
    image[23u*sector_size]=0x11; image[23u*sector_size+1]=0x22;
    image[23u*sector_size+2]=0x33; image[23u*sector_size+3]=0x44;
        return image;
}
} // namespace

struct FailingSource final : PspBlockSource {
    explicit FailingSource(std::uint64_t bytes): limit(bytes) {}
    [[nodiscard]] std::uint64_t size() const noexcept override { return limit; }
    [[nodiscard]] PspStorageStatus read(
        std::uint64_t, std::span<std::uint8_t>) const noexcept override {
        return PspStorageStatus::ReadFailed;
    }
        std::uint64_t limit;
};

int main() {
    PspIso9660Image iso;
    auto image=make_iso();
    expect(iso.open(image)==PspIsoStatus::Ok,"open valid ISO9660 image");

    std::vector<PspIsoEntry> root;
    expect(iso.list_directory("/",root)==PspIsoStatus::Ok,"list root directory");
    expect(root.size()==1 && root[0].name=="PSP_GAME","find PSP_GAME directory");

    std::vector<PspIsoEntry> game;
    expect(iso.list_directory("PSP_GAME",game)==PspIsoStatus::Ok,"list PSP_GAME directory");
    expect(game.size()==1 && game[0].name=="SYSDIR","find SYSDIR directory");

    std::span<const std::uint8_t> contents;
    expect(iso.read_file("/psp_game/sysdir/eboot.bin",contents)==PspIsoStatus::Ok,
           "case-insensitive nested file lookup strips ISO version suffix");
    expect(contents.size()==4 && contents[0]==0x11 && contents[3]==0x44,
           "read bounded file payload");

    expect(iso.read_file("PSP_GAME",contents)==PspIsoStatus::IsDirectory,
           "reject reading a directory as a file");
    expect(iso.read_file("MISSING.BIN",contents)==PspIsoStatus::NotFound,
           "report missing file");

    auto invalid_extent=image;
    const auto psp_game_record=20u*PspIso9660Image::kSectorSize+68u;
    for(unsigned i=0;i<4;++i) invalid_extent[psp_game_record+2u+i]=0xFFu;
    PspIso9660Image out_of_range;
    expect(out_of_range.open(invalid_extent)==PspIsoStatus::Ok,"open ISO with child extent to test lazy bounds");
    std::vector<PspIsoEntry> invalid_children;
    expect(out_of_range.list_directory("PSP_GAME",invalid_children)==PspIsoStatus::OutOfRange,
           "reject directory extent outside image bounds");

    auto invalid=image;
    invalid[16u*PspIso9660Image::kSectorSize+1]='X';
    PspIso9660Image bad;
    expect(bad.open(invalid)==PspIsoStatus::InvalidVolumeDescriptor,
           "reject invalid primary volume descriptor");

    PspMemoryBlockSource memory_source(image);
    PspIso9660Image sourced;
    expect(sourced.open(memory_source)==PspIsoStatus::Ok,"open ISO through a block source");
    std::vector<PspIsoEntry> sourced_root;
    expect(sourced.list_directory("/",sourced_root)==PspIsoStatus::Ok &&
               sourced_root.size()==1 && sourced_root[0].name=="PSP_GAME",
           "list directories through a block source");

    std::uint32_t file_size=0;
    expect(sourced.file_size("PSP_GAME/SYSDIR/EBOOT.BIN",file_size)==PspIsoStatus::Ok &&
               file_size==4,"report file size through a block source");

    std::uint8_t small[3]{};
    std::uint32_t copied=0;
    expect(sourced.read_file("PSP_GAME/SYSDIR/EBOOT.BIN",std::span<std::uint8_t>(small),copied)==
               PspIsoStatus::InvalidArgument,
           "reject undersized destination buffer");

    std::uint8_t buffer[8]{};
    expect(sourced.read_file("PSP_GAME/SYSDIR/EBOOT.BIN",std::span<std::uint8_t>(buffer),copied)==
               PspIsoStatus::Ok && copied==4 && buffer[0]==0x11 && buffer[3]==0x44,
           "copy file payload out of a block source");

    std::span<const std::uint8_t> view;
    expect(sourced.read_file("PSP_GAME/SYSDIR/EBOOT.BIN",view)==PspIsoStatus::InvalidArgument,
           "refuse zero-copy file views for non-memory sources");

    const std::string path="/tmp/vr_iso9660_source_test.iso";
    { std::ofstream out(path,std::ios::binary); out.write(reinterpret_cast<const char*>(image.data()),
        static_cast<std::streamsize>(image.size())); }
    PspFileBlockSource file_source;
    expect(file_source.open(path)==PspStorageStatus::Ok,"open file-backed disc image");
    PspIso9660Image from_file;
    expect(from_file.open(file_source)==PspIsoStatus::Ok,"open ISO over a file-backed source");
    expect(from_file.read_file("PSP_GAME/SYSDIR/EBOOT.BIN",std::span<std::uint8_t>(buffer),copied)==
               PspIsoStatus::Ok && copied==4 && buffer[2]==0x33,
           "read file payload from a file-backed source");
    std::remove(path.c_str());

    FailingSource failing(image.size());
    PspIso9660Image unreadable;
    expect(unreadable.open(failing)==PspIsoStatus::StorageFailure,
           "surface storage read failures on open");

    auto oversized=image;
    const auto root_size=16u*PspIso9660Image::kSectorSize+156u+10u;
    for(unsigned i=0;i<4;++i)
        oversized[root_size+i]=static_cast<std::uint8_t>(
            (PspIso9660Image::kMaxDirectoryBytes+1u)>>(i*8u));
    PspIso9660Image huge;
    expect(huge.open(oversized)==PspIsoStatus::Ok,"open ISO with oversized root extent");
    std::vector<PspIsoEntry> huge_entries;
    expect(huge.list_directory("/",huge_entries)==PspIsoStatus::InvalidDirectoryRecord,
           "reject directory extents beyond the bounded read budget");

    if(failures){std::cerr<<failures<<" ISO9660 tests failed\n";return EXIT_FAILURE;}
    std::cout<<"All PSP ISO9660 tests passed\n";
    return EXIT_SUCCESS;
}
