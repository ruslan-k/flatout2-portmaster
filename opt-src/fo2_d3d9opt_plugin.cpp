// Optimized d3d9_gles plugin for FlatOut 2 ARM64 (v2.3.2) on RK3326 / Cortex-A35.
// Keeps 100% of the official PGO-compiled guest code in fo2.aarch64 untouched while replacing
// the d3d9_gles translation unit with lazy FBO binding, flat state blocks, dirty-state tracking,
// cached vertex layouts, fast uniform packing, and cached static-VB frustum/sub-pixel culling.

#define FO2_D3D9OPT_PLUGIN 1

// Isolate our optimized C++ namespaces so ELF dynamic linking never interposes back to fo2.aarch64's d3d9_gles.o!
#define d3d9_gles     d3d9_gles_opt
#define glsc          glsc_opt
#define presenter     presenter_opt
#define D3D9ComObject D3D9ComObject_opt

// Rename all 16 d3d9_gles.o entry points so dlsym(RTLD_DEFAULT, ...) resolves cleanly to fo2.aarch64.
#define Direct3DCreate9            opt_Direct3DCreate9
#define dxvkAndroidSetWindow       opt_dxvkAndroidSetWindow
#define dxvkAndroidGetWindowHandle opt_dxvkAndroidGetWindowHandle
#define dxvkAndroidSetRenderSize   opt_dxvkAndroidSetRenderSize
#define getD3D9PresentCount        opt_getD3D9PresentCount
#define d3d9AddNotice              opt_d3d9AddNotice
#define d3d9NoteGameThread         opt_d3d9NoteGameThread
#define toggleD3D9FpsCounter       opt_toggleD3D9FpsCounter
#define requestD3D9Screenshot      opt_requestD3D9Screenshot
#define glesUploadDecodedLevel     opt_glesUploadDecodedLevel
#define glesDrawIndexedInstanced   opt_glesDrawIndexedInstanced
#define nfsWaitAdd                 opt_nfsWaitAdd
#define nfsCsWait                  opt_nfsCsWait
#define nfsIsGameThread            opt_nfsIsGameThread
#define nfsSetPaceOnGameThread     opt_nfsSetPaceOnGameThread
#define nfsEmulatePace             opt_nfsEmulatePace

#include "d3d9_gles.cpp"
#include "fo2_video_opt.h"

#undef Direct3DCreate9
#undef dxvkAndroidSetWindow
#undef dxvkAndroidGetWindowHandle
#undef dxvkAndroidSetRenderSize
#undef getD3D9PresentCount
#undef d3d9AddNotice
#undef d3d9NoteGameThread
#undef toggleD3D9FpsCounter
#undef requestD3D9Screenshot
#undef glesUploadDecodedLevel
#undef glesDrawIndexedInstanced
#undef nfsWaitAdd
#undef nfsCsWait
#undef nfsIsGameThread
#undef nfsSetPaceOnGameThread
#undef nfsEmulatePace

extern "C" void opt_d3d9AddNotice(const char* text, uint32_t rgba, int seconds);
extern "C" void opt_d3d9NoteGameThread();

#include <dlfcn.h>
#include <elf.h>
#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// Look up a local symbol in the main executable's ELF .symtab (for non-PIE EXEC or PIE via dl_iterate_phdr).
void* findExeLocalSymbol(const char* targetName) {
    uintptr_t loadBias = 0;
    dl_iterate_phdr([](struct dl_phdr_info* info, size_t, void* data) -> int {
        if (!info->dlpi_name || info->dlpi_name[0] == '\0') {
            *static_cast<uintptr_t*>(data) = static_cast<uintptr_t>(info->dlpi_addr);
            return 1;
        }
        return 0;
    }, &loadBias);

    int fd = open("/proc/self/exe", O_RDONLY);
    if (fd < 0) return nullptr;
    struct stat st{};
    if (fstat(fd, &st) != 0 || st.st_size < static_cast<off_t>(sizeof(Elf64_Ehdr))) {
        close(fd);
        return nullptr;
    }
    void* map = mmap(nullptr, static_cast<size_t>(st.st_size), PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (map == MAP_FAILED) return nullptr;

    void* result = nullptr;
    const uint8_t* base = static_cast<const uint8_t*>(map);
    const auto* ehdr = reinterpret_cast<const Elf64_Ehdr*>(base);
    if (std::memcmp(ehdr->e_ident, ELFMAG, SELFMAG) == 0 && ehdr->e_ident[EI_CLASS] == ELFCLASS64 &&
        ehdr->e_shoff && ehdr->e_shnum) {
        const auto* shdrs = reinterpret_cast<const Elf64_Shdr*>(base + ehdr->e_shoff);
        for (uint16_t i = 0; i < ehdr->e_shnum && !result; ++i) {
            if (shdrs[i].sh_type != SHT_SYMTAB || shdrs[i].sh_link >= ehdr->e_shnum) continue;
            const auto* syms = reinterpret_cast<const Elf64_Sym*>(base + shdrs[i].sh_offset);
            const size_t nsyms = shdrs[i].sh_size / sizeof(Elf64_Sym);
            const char* strtab = reinterpret_cast<const char*>(base + shdrs[shdrs[i].sh_link].sh_offset);
            const size_t strsz = shdrs[shdrs[i].sh_link].sh_size;
            for (size_t j = 0; j < nsyms; ++j) {
                if (syms[j].st_name < strsz && syms[j].st_value &&
                    std::strcmp(strtab + syms[j].st_name, targetName) == 0) {
                    result = reinterpret_cast<void*>(loadBias + syms[j].st_value);
                    break;
                }
            }
        }
    }
    munmap(map, static_cast<size_t>(st.st_size));
    return result;
}

bool installArm64Jump(void* from, void* to) {
    if (!from || !to || from == to) return false;
    const uintptr_t addr = reinterpret_cast<uintptr_t>(from);
    const uintptr_t pageSize = static_cast<uintptr_t>(sysconf(_SC_PAGESIZE));
    const uintptr_t pageStart = addr & ~(pageSize - 1);
    const uintptr_t pageEnd = (addr + 16 + pageSize - 1) & ~(pageSize - 1);
    if (mprotect(reinterpret_cast<void*>(pageStart), pageEnd - pageStart, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        return false;
    }
    uint32_t* insn = reinterpret_cast<uint32_t*>(addr);
    insn[0] = 0x58000050u;  // ldr x16, #8
    insn[1] = 0xD61F0200u;  // br x16
    uint64_t target = reinterpret_cast<uint64_t>(to);
    std::memcpy(&insn[2], &target, sizeof(target));
    __builtin___clear_cache(reinterpret_cast<char*>(addr), reinterpret_cast<char*>(addr + 16));
    mprotect(reinterpret_cast<void*>(pageStart), pageEnd - pageStart, PROT_READ | PROT_EXEC);
    return true;
}

__attribute__((constructor))
void fo2D3D9OptInit() {
    if (const char* e = std::getenv("FO2_D3D9_OPT"); e && e[0] == '0') return;
    void* probe1 = dlsym(RTLD_DEFAULT, "Direct3DCreate9");
    void* probe2 = dlsym(RTLD_DEFAULT, "d3d9NoteGameThread");
    if (!probe1 || !probe2) return;

    struct Hook { const char* sym; void* dst; };
    const Hook hooks[] = {
        {"Direct3DCreate9", reinterpret_cast<void*>(&opt_Direct3DCreate9)},
        {"dxvkAndroidSetWindow", reinterpret_cast<void*>(&opt_dxvkAndroidSetWindow)},
        {"dxvkAndroidGetWindowHandle", reinterpret_cast<void*>(&opt_dxvkAndroidGetWindowHandle)},
        {"dxvkAndroidSetRenderSize", reinterpret_cast<void*>(&opt_dxvkAndroidSetRenderSize)},
        {"getD3D9PresentCount", reinterpret_cast<void*>(&opt_getD3D9PresentCount)},
        {"d3d9AddNotice", reinterpret_cast<void*>(&opt_d3d9AddNotice)},
        {"d3d9NoteGameThread", reinterpret_cast<void*>(&opt_d3d9NoteGameThread)},
        {"_Z20toggleD3D9FpsCounterv", reinterpret_cast<void*>(&opt_toggleD3D9FpsCounter)},
        {"_Z21requestD3D9Screenshotv", reinterpret_cast<void*>(&opt_requestD3D9Screenshot)},
        {"_Z22glesUploadDecodedLevelP17IDirect3DTexture9jPKhS2_", reinterpret_cast<void*>(&opt_glesUploadDecodedLevel)},
        {"_Z24glesDrawIndexedInstancedP16IDirect3DDevice9PKjPKtjjPKf", reinterpret_cast<void*>(&opt_glesDrawIndexedInstanced)},
        {"nfsWaitAdd", reinterpret_cast<void*>(&opt_nfsWaitAdd)},
        {"nfsCsWait", reinterpret_cast<void*>(&opt_nfsCsWait)},
        {"nfsIsGameThread", reinterpret_cast<void*>(&opt_nfsIsGameThread)},
        {"nfsSetPaceOnGameThread", reinterpret_cast<void*>(&opt_nfsSetPaceOnGameThread)},
        {"nfsEmulatePace", reinterpret_cast<void*>(&opt_nfsEmulatePace)},
        {"fo2_video_available", reinterpret_cast<void*>(&opt_fo2_video_available)},
        {"fo2_video_close", reinterpret_cast<void*>(&opt_fo2_video_close)},
        {"fo2_video_decode_frame", reinterpret_cast<void*>(&opt_fo2_video_decode_frame)},
    };
    int ok = 0;
    for (const auto& h : hooks) {
        void* orig = dlsym(RTLD_DEFAULT, h.sym);
        if (orig && installArm64Jump(orig, h.dst)) {
            ++ok;
        } else {
            std::fprintf(stderr, "[FO2 OPT] failed to hook %s (orig=%p)\n", h.sym, orig);
        }
    }
    bool videoBlitHooked = false;
    if (void* blitOrig = findExeLocalSymbol("sub_004C8B90")) {
        videoBlitHooked = installArm64Jump(blitOrig, reinterpret_cast<void*>(&opt_fo2_video_blit_bgr24_to_bgrx32));
    }
    const char* c = std::getenv("FO2_CULL_PX");
    std::printf("[FO2 OPT] d3d9_gles optimizer active (%d/%zu hooks, video-blit=%s, cortex-a35, lazy-FBO, flat-SB, dirty-state, cull_px=%s)\n",
                ok, sizeof(hooks) / sizeof(hooks[0]), videoBlitHooked ? "NEON" : "off", c ? c : "3.0");
    std::fflush(stdout);
}

}  // namespace
