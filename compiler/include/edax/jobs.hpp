#pragma once
// How much of a build runs at once. Every piece of work that keeps a core busy (a target's front
// end, an LLVM unit, a C/C++ file, a target's link) holds a job slot while it runs, so targets
// built at the same time share the cores instead of each starting a thread per core.
// `--jobs=N` sets the number of slots; the default is the number of hardware threads.

#include <cstddef>
#include <functional>

namespace edax::jobs {

// The number of slots (at least 1).
void     set_limit(unsigned slots);
unsigned limit();

// Holds a slot from construction to destruction; waits while every slot is taken.
class Slot {
public:
    Slot();
    ~Slot();
    Slot(const Slot&)            = delete;
    Slot& operator=(const Slot&) = delete;
};

// Gives up the calling thread's slot until destruction (while it waits for something that
// isn't a slot), then takes one again.
class Pause {
public:
    Pause();
    ~Pause();
    Pause(const Pause&)            = delete;
    Pause& operator=(const Pause&) = delete;
};

// Calls work(0) ... work(count - 1), each once, on the calling thread and on helper threads that
// each hold a slot while they work. The calling thread must hold a slot itself: it works on the
// items with that one, so the call finishes even when no other slot comes free.
void parallel_for(std::size_t count, const std::function<void(std::size_t)>& work);

} // namespace edax::jobs
