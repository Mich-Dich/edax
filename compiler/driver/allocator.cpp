// `operator new` and `delete` of edaxc. The compiler makes and drops millions of small nodes, names and lists, and a
// general allocator's care for each of them was an eighth of a build. Here a small block comes from a list of its size
// that only its thread touches, and goes back to the list of the thread that frees it. The memory stays with the process,
// which ends soon after. Blocks over `largest_small` bytes, and everything where the address range can't be had, use malloc.
//
// The small blocks live in one reserved range of addresses, cut into spans of one block size each: whether a pointer is
// a small block, and how big it is, follows from its address, so blocks need no header.

#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <new>

#if defined(__linux__) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)

#include <sys/mman.h>

namespace {

constexpr std::size_t most_bytes = std::size_t{1} << 36;       // the range asked for first: reserved, not used
constexpr std::size_t least_bytes = std::size_t{1} << 30;      // the smallest one taken when that much can't be had
constexpr std::size_t span_bytes = std::size_t{1} << 16;
constexpr std::size_t grab_bytes = std::size_t{1} << 21;       // what a thread takes from the range at once
constexpr std::size_t largest_small = 4096;

// The size class of a block: steps of 16 bytes up to 512, of 128 from there on.
constexpr std::size_t class_of(std::size_t size) { return size <= 512 ? (size + 15) / 16 : 28 + (size + 127) / 128; }
constexpr std::size_t size_of(std::size_t cls) { return cls <= 32 ? cls * 16 : (cls - 28) * 128; }
constexpr std::size_t classes = class_of(largest_small) + 1;
static_assert(class_of(512) == 32 && class_of(513) == 33 && size_of(33) == 640 && size_of(classes - 1) == largest_small);

struct free_block { free_block* next; };

// The lists of one thread, kept for the next thread when it ends
struct lists {
    free_block*     free[classes] = {};
    char*           fresh[classes] = {};                       // the untouched rest of the newest span of each size
    char*           fresh_end[classes] = {};
    char*           spans = nullptr;                           // the untouched rest of the newest grab
    char*           spans_end = nullptr;
    lists*          next_idle = nullptr;
};

char*                       range = nullptr;                   // nullptr: not available
std::size_t                 range_bytes = 0;
char*                       range_next = nullptr;
std::uint8_t                span_class[most_bytes / span_bytes];
lists*                      idle = nullptr;
constinit std::mutex        lock;                              // of range_next and idle
constinit thread_local lists* mine = nullptr;

struct at_thread_end {
    ~at_thread_end() {
        if (mine == nullptr) return;
        std::lock_guard hold(lock);
        mine->next_idle = idle;
        idle = mine;
        mine = nullptr;                                        // a later free of this thread takes lists again
    }
};
thread_local at_thread_end  ending;

lists* take_lists() {
    std::lock_guard hold(lock);
    if (range_next == nullptr) {
        void* got = MAP_FAILED;
        for (std::size_t size = most_bytes; got == MAP_FAILED && size >= least_bytes; size /= 2) {
            range_bytes = size;
            got = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        }
        range_next = got == MAP_FAILED ? reinterpret_cast<char*>(1) : static_cast<char*>(got);
        if (got != MAP_FAILED) {
            std::size_t skipped = (grab_bytes - reinterpret_cast<std::uintptr_t>(range_next) % grab_bytes) % grab_bytes;
            range_next += skipped;
            range_bytes -= skipped;
            range = range_next;
            // Most of the time a short build spends in the kernel is page faults: one for 2 MB instead of 512.
            madvise(range, range_bytes, MADV_HUGEPAGE);
        }
    }
    lists* out = idle;
    if (out != nullptr) {
        idle = out->next_idle;
    } else {
        void* room = std::malloc(sizeof(lists));
        if (room == nullptr) return nullptr;
        out = new (room) lists();
    }
    mine = out;
    (void)&ending;                                             // registers the destructor
    return out;
}

// A block of a size whose list is empty; nullptr when there is no room
[[gnu::noinline]] void* take_fresh(std::size_t cls) {
    lists* own = mine != nullptr ? mine : take_lists();
    if (own == nullptr || range == nullptr) return nullptr;
    if (free_block* b = own->free[cls]) {                      // lists of an earlier thread
        own->free[cls] = b->next;
        return b;
    }
    std::size_t size = size_of(cls);
    if (own->fresh[cls] == nullptr || own->fresh[cls] + size > own->fresh_end[cls]) {
        if (own->spans == own->spans_end) {
            std::lock_guard hold(lock);
            if (range_next + 2 * grab_bytes > range + range_bytes) return nullptr;
            own->spans = range_next;
            range_next += grab_bytes;
            own->spans_end = range_next;
        }
        span_class[static_cast<std::size_t>(own->spans - range) / span_bytes] = static_cast<std::uint8_t>(cls);
        own->fresh[cls] = own->spans;
        own->spans += span_bytes;
        own->fresh_end[cls] = own->spans;
    }
    void* out = own->fresh[cls];
    own->fresh[cls] += size;
    return out;
}

[[gnu::noinline]] void* take_large(std::size_t size) {
    for (;;) {
        if (void* p = std::malloc(size)) return p;
        std::new_handler handler = std::get_new_handler();
        if (handler == nullptr) throw std::bad_alloc();
        handler();
    }
}

inline void* take(std::size_t size) {
    if (size <= largest_small) {
        std::size_t cls = size == 0 ? 1 : class_of(size);
        if (lists* own = mine) {
            if (free_block* b = own->free[cls]) {
                own->free[cls] = b->next;
                return b;
            }
        }
        if (void* p = take_fresh(cls)) return p;
    }
    return take_large(size);
}

inline void give(void* p) {
    std::size_t at = static_cast<std::size_t>(static_cast<char*>(p) - range);
    if (range == nullptr || at >= range_bytes) {               // also nullptr
        std::free(p);
        return;
    }
    lists* own = mine != nullptr ? mine : take_lists();
    if (own == nullptr) return;
    std::size_t cls = span_class[at / span_bytes];
    auto* b = static_cast<free_block*>(p);
    b->next = own->free[cls];
    own->free[cls] = b;
}

} // namespace

void* operator new(std::size_t size) { return take(size); }
void* operator new[](std::size_t size) { return take(size); }
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try { return take(size); } catch (...) { return nullptr; }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try { return take(size); } catch (...) { return nullptr; }
}
void operator delete(void* p) noexcept { give(p); }
void operator delete[](void* p) noexcept { give(p); }
void operator delete(void* p, std::size_t) noexcept { give(p); }
void operator delete[](void* p, std::size_t) noexcept { give(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { give(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { give(p); }

#endif
