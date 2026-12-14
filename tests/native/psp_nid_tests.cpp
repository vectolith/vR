// The import resolver turns a Sony symbol name into the NID the SDK would have
// linked against. The expected values below are published NIDs, so this pins the
// hash, its byte order and the registry all at once.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <set>
#include <string>

#include "psp_nid.h"
#include "psp_syscalls.h"

namespace {

int failures = 0;

void expect(bool condition, const std::string& name) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << name << "\n";
    }
}

} // namespace

int main() {
    using vr::psp::PspNidEntry;
    using vr::psp::psp_default_import_bindings;
    using vr::psp::psp_nid;
    using vr::psp::psp_nid_lookup;
    using vr::psp::psp_nid_registry;

    struct Known { const char* name; std::uint32_t nid; };
    const Known known[] = {
        {"sceIoOpen", 0x109F50BCu},
        {"sceKernelCreateThread", 0x446D8DE6u},
        {"sceKernelDelayThread", 0xCEADEB47u},
        {"sceKernelGetThreadId", 0x293B45B8u},
        {"sceKernelGetSystemTimeWide", 0x82BC5777u},
    };
    for (const Known& item : known) {
        const std::uint32_t got = psp_nid(item.name);
        if (got != item.nid) {
            std::printf("%s: got %08x want %08x\n", item.name, got, item.nid);
        }
        expect(got == item.nid, std::string("published NID for ") + item.name);
    }

    // Empty input still hashes: the digest of the empty string starts with
    // 0xda39a3ee, which read little-endian is the resolver's value.
    expect(psp_nid("") == 0xEEA339DAu, "the empty name hashes to SHA-1 of nothing");

    const auto registry = psp_nid_registry();
    expect(!registry.empty(), "the registry is populated");

    std::set<std::uint32_t> seen;
    for (const PspNidEntry& entry : registry) {
        const std::uint32_t nid = psp_nid(entry.function);
        expect(seen.insert(nid).second, std::string("no duplicate NID for ") + std::string(entry.function));
        expect(!entry.library.empty() && !entry.function.empty(), "every row names its library and function");
        const PspNidEntry* found = psp_nid_lookup(nid);
        expect(found != nullptr, std::string("lookup finds ") + std::string(entry.function));
        if (found != nullptr) expect(found->service == entry.service, "lookup returns the same service");
    }

    expect(psp_nid_lookup(0xDEADBEEFu) == nullptr, "an unknown NID resolves to nothing");

    const auto bindings = psp_default_import_bindings();
    expect(bindings.size() == registry.size(), "one binding per registry row");
    expect(bindings.size() == psp_default_import_bindings().size(), "the binding table is built once");

    int thread_services = 0;
    int io_services = 0;
    for (const PspNidEntry& entry : registry) {
        if (entry.library == "ThreadManForUser") ++thread_services;
        if (entry.library == "IoFileMgrForUser") ++io_services;
    }
    // No service may sit in the kernel without an import that reaches it: a
    // guest can only enter through a NID, so an unreachable service is dead code.
    std::set<std::uint32_t> services;
    for (const PspNidEntry& entry : registry) services.insert(entry.service);
    for (std::uint32_t service = 1; service < vr::psp::kVrSyscallCount; ++service) {
        expect(services.count(service) == 1,
               "service " + std::to_string(service) + " has an importable NID");
    }

    expect(thread_services >= 20, "the thread manager surface is covered");
    expect(io_services >= 9, "the file manager surface is covered");

    if (failures == 0) {
        std::printf("psp_nid_tests: ok (%zu rows)\n", registry.size());
        return 0;
    }
    std::cerr << "psp_nid_tests: " << failures << " failure(s)\n";
    return 1;
}
