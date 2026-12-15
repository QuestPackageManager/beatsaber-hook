#pragma once

#include "api.hpp"

#include <cstddef>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>

namespace i2c {
    // STL allocator for scanned, explicitly freed GC storage. Nonempty
    // allocations require an enabled GC; there is no native-heap fallback.
    template <typename T>
    struct gc_allocator {
        using value_type = T;
        using is_always_equal = std::true_type;

        constexpr gc_allocator() noexcept = default;

        template <typename U>
        constexpr gc_allocator(gc_allocator<U> const&) noexcept {}

        template <typename U>
        constexpr bool operator==(gc_allocator<U> const&) const noexcept { return true; }

        // Allocates `count` elements from the GC and reports failure in band. Nothing here throws: the API it
        // calls is exported `noexcept`, and the il2cpp entry points it goes through are C.
        [[nodiscard]] i2c::result<T*> try_allocate(std::size_t count) const noexcept {
            if (count == 0) return static_cast<T*>(nullptr);
            if (count > std::numeric_limits<std::size_t>::max() / sizeof(T))
                return i2c::result<T*>(std::unexpect, fmt::format("allocating {} elements of {} bytes overflows the size", count, sizeof(T)));

            functions::initialize();
            if (!functions::gc_alloc_fixed || !functions::gc_free_fixed || !functions::gc_is_disabled ||
                functions::gc_is_disabled()) {
                return i2c::result<T*>(std::unexpect, "the garbage collector is unavailable or disabled, which this allocator has no native heap fallback for");
            }
            auto* memory = static_cast<T*>(functions::gc_alloc_fixed(count * sizeof(T)));
            if (!memory)
                return i2c::result<T*>(std::unexpect, fmt::format("the garbage collector refused an allocation of {} bytes", count * sizeof(T)));
            return memory;
        }

        // Same, reporting failure the way the allocator named requirements demand: std::bad_alloc, or
        // std::bad_array_new_length for a count no object array of T can have. A container treats anything else
        // as a contract violation, so this is try_allocate plus that throw and nothing more. It is header-only,
        // so the throw and the container's catch are compiled into the same DSO and see the same typeinfo.
        [[nodiscard]] T* allocate(std::size_t count) const {
            if (count > std::numeric_limits<std::size_t>::max() / sizeof(T)) throw std::bad_array_new_length();
            auto memory = try_allocate(count);
            if (!memory) {
                i2c::logger.warn("gc_allocator: {}", memory.error());
                throw std::bad_alloc();
            }
            return *memory;
        }

        template <typename U>
        void destroy(U* object) const noexcept(std::is_nothrow_destructible_v<U>) {
            std::destroy_at(object);
            // GC scans unused capacity too. Volatile keeps these stores from
            // being removed after the element's lifetime has ended.
            auto* bytes = reinterpret_cast<volatile unsigned char*>(object);
            for (std::size_t i = 0; i < sizeof(U); ++i) bytes[i] = 0;
        }

        void deallocate(T* memory, std::size_t) const noexcept {
            // Existing blocks must still be releasable if GC is disabled later.
            if (memory) functions::gc_free_fixed(memory);
        }
    };
}
