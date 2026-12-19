#include "binary.hpp"

#include "scotland2/modloader.h"
#include "tests.hpp"

#include <cstddef>
#include <cstdlib>
#include <link.h>
#include <unistd.h>

TEST(binary_build_id) {
    // The second word reproduces the leading zero in Beat Saber 1.47's libil2cpp.so.
    struct TestElf {
        ElfW(Ehdr) header {};
        ElfW(Shdr) sections[2] {};
        ElfW(Nhdr) note { 4, 20, NT_GNU_BUILD_ID };
        char name[4] = "GNU";
        uint8_t id[20] = {0x00, 0x01, 0x02, 0x03, 0x0b, 0x40, 0x0d, 0xfe, 0, 0, 0, 0, 0xff, 0xab, 0xcd, 0x12, 0, 0, 0, 0x0f};
    } elf;
    elf.header.e_shoff = offsetof(TestElf, sections);
    elf.header.e_shentsize = sizeof(ElfW(Shdr));
    elf.header.e_shnum = 2;
    elf.sections[1].sh_type = SHT_NOTE;
    elf.sections[1].sh_offset = offsetof(TestElf, note);
    elf.sections[1].sh_size = sizeof(elf.note) + sizeof(elf.name) + sizeof(elf.id);

    auto path = std::string(modloader_get_files_dir()) + "/build-id-XXXXXX";
    int fd = mkstemp(path.data());
    if (fd < 0) {
        LOG_FAIL("Could not create the build ID fixture");
        return;
    }
    auto written = write(fd, &elf, sizeof(elf));
    close(fd);
    auto id = written == sizeof(elf) ? i2c::binary::get_build_id(path) : std::nullopt;
    unlink(path.c_str());

    if (id != "000102030b400dfe00000000ffabcd120000000f") {
        LOG_FAIL("Incorrect GNU build ID: {}", id.value_or("<missing>"));
        return;
    }
    LOG_OK("GNU build ID preserves leading zeroes and byte order");
}
