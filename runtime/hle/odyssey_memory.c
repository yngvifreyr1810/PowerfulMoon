// HD texture packs with Extended memory (#279): the game's heaps grow by what a kingdom's resources were given.
//
// How the game sizes its memory: nninitStartup asks nn::os::SetMemoryHeapSize for the whole heap (3200 MB 1.0.0 /
// 3120 MB 1.4.1; 6144 MB with HDPacks.com's pack) and takes blocks for malloc out of it; sead::Arena::initialize then
// takes sead's own block, a fixed size from nnMain (3068 MB 1.0.0; 6108 MB with that pack), with
// nn::os::AllocateMemoryBlock - RootHeap is that block. StationedHeap and SequenceHeap, below it, take what their parent
// has left. "WorldHeapResource", in the sequence heap, has a fixed size again, which runtime/code_patches.c raises in
// the patched main when Extended memory is on and a pack raised it (code_patches_world_raise: the instruction is
// direct-called game code, out of a hook's reach). The heap and sead's block grow here by as much, so the heaps between
// have the room. Nothing raised (the unmodded game, no such pack, Extended memory off): nothing changes.
#include "../hle.h"
#include "../code_patches.h"

uint64_t loader_find_symbol(const char *name);
bool loader_main_is_v141(void);
void guest_call(Cpu *c, uint64_t addr);

static uint64_t g_extra;  // bytes the heap grew by at this boot (0: none)
RT_ON_RESET(memory_reset) { g_extra = 0; }  // (a reboot asks again)

static void call_sdk(Cpu *c, const char *sym, uint64_t *cache) {
    if (!*cache) *cache = loader_find_symbol(sym);
    if (!*cache) FATAL("memory: no SDK implementation of %s\n", sym);
    uint64_t lr = c->x[30];
    guest_call(c, *cache);
    c->x[30] = lr;
}

// nn::os::SetMemoryHeapSize(size_t): nninitStartup's, at boot
HLE_FUNC("_ZN2nn2os17SetMemoryHeapSizeEm", odyssey_heap_size) {
    static uint64_t a;
    uint64_t want = c->x[0];
    uint64_t extra = rt_extended_memory() ? (code_patches_world_raise() + (2ull << 20) - 1) & ~((2ull << 20) - 1) : 0;
    if (extra && !g_extra && want + extra <= HEAP_MAX) {
        c->x[0] = want + extra;
        call_sdk(c, "_ZN2nn2os17SetMemoryHeapSizeEm", &a);
        if (c->x[0] == 0) {  // (nn::Result 0: done)
            g_extra = extra;
            LOG("[memory] the game's heap: %llu MB asked for, %llu MB given (%llu MB more for a kingdom's resources)\n",
                (unsigned long long)(want >> 20), (unsigned long long)((want + extra) >> 20),
                (unsigned long long)(extra >> 20));
            return;
        }
        LOG("[memory] %llu MB for the game's heap refused (%#llx): it gets the %llu MB it asked for\n",
            (unsigned long long)((want + extra) >> 20), (unsigned long long)c->x[0], (unsigned long long)(want >> 20));
        c->x[0] = want;
    } else if (extra && !g_extra) {
        LOG("[memory] the game's heap: %llu MB + %llu MB is over the %llu MB it may grow to - not raised\n",
            (unsigned long long)(want >> 20), (unsigned long long)(extra >> 20), (unsigned long long)(HEAP_MAX >> 20));
    }
    call_sdk(c, "_ZN2nn2os17SetMemoryHeapSizeEm", &a);
}

// nn::os::AllocateMemoryBlock(uintptr_t *address, size_t size). From sead::Arena::initialize (lr: right after its call,
// where it stores the size it was asked for, x19 - registers live in Cpu here, so the caller reads the new one): sead's
// block, RootHeap, grows by the heap's extra. Other callers: as they ask.
HLE_FUNC("_ZN2nn2os19AllocateMemoryBlockEPmm", odyssey_memory_block) {
    static uint64_t a;
    uint64_t arena_ret = loader_main_is_v141() ? 0x70009566c4ull : 0x700076fef0ull;
    if (g_extra && c->x[30] == arena_ret && c->x[19] && c->x[1] >= c->x[19]) {
        uint64_t asked = c->x[19], out = c->x[0], size = c->x[1];
        c->x[1] += g_extra;
        call_sdk(c, "_ZN2nn2os19AllocateMemoryBlockEPmm", &a);
        if (c->x[0] == 0) {
            c->x[19] = asked + g_extra;
            LOG("[memory] RootHeap: %llu MB + %llu MB\n", (unsigned long long)(asked >> 20),
                (unsigned long long)(g_extra >> 20));
            return;
        }
        LOG("[memory] RootHeap: %llu MB more refused (%#llx)\n", (unsigned long long)(g_extra >> 20),
            (unsigned long long)c->x[0]);
        c->x[0] = out, c->x[1] = size;  // (asked again as the game asked)
    }
    call_sdk(c, "_ZN2nn2os19AllocateMemoryBlockEPmm", &a);
}
