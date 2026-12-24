#pragma once

#include <optional>
#include <tuple>

namespace i2c::detail {
    template <typename Match>
    auto metadata_address(std::optional<Match> const& match) noexcept {
        return match ? std::get<2>(*match) : nullptr;
    }
}
