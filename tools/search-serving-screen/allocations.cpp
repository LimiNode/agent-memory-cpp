#include <cstdlib>
#include <new>

// Ordinary C++ allocations on this thread, not MDBX or aligned allocations.
thread_local std::size_t allocations, requested;

void* operator new(std::size_t n) {
    ++allocations;
    requested += n;
    if (void* p = std::malloc(n == 0 ? 1 : n)) return p;
    throw std::bad_alloc();
}

void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
