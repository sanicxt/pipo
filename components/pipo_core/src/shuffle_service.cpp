#include "pipo/shuffle_service.hpp"

#include <algorithm>
#include <cstdlib>

namespace pipo {

namespace {
constexpr uint32_t kMaxRangeMs = 3600000U;  // also keeps max - min + 1 from wrapping to 0
}

void ShuffleService::restore(bool enabled, uint32_t expr_min_ms, uint32_t expr_max_ms, uint32_t neutral_min_ms, uint32_t neutral_max_ms) {
    enabled_ = enabled;
    set_expr_range(expr_min_ms, expr_max_ms);
    set_neutral_range(neutral_min_ms, neutral_max_ms);
    reset();
}

void ShuffleService::reset() {
    needs_init_ = true;
    expression_phase_ = false;
    next_change_ms_ = 0;
    last_shuffle_index_ = -1;
}

void ShuffleService::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (enabled_) {
        reset();
    }
}

void ShuffleService::set_expr_range(uint32_t min_ms, uint32_t max_ms) {
    expr_min_ms_ = std::min(min_ms, kMaxRangeMs);
    expr_max_ms_ = std::clamp(max_ms, expr_min_ms_, kMaxRangeMs);
}

void ShuffleService::set_neutral_range(uint32_t min_ms, uint32_t max_ms) {
    neutral_min_ms_ = std::min(min_ms, kMaxRangeMs);
    neutral_max_ms_ = std::clamp(max_ms, neutral_min_ms_, kMaxRangeMs);
}

bool ShuffleService::should_emit(uint32_t now_ms, bool reacting, bool training, const char** command_out) {
    if (!enabled_ || reacting || training) {
        return false;
    }
    if (needs_init_) {
        needs_init_ = false;
        expression_phase_ = false;
        // After a reset (e.g. manual command), wait for a full expression cycle 
        // before emitting "neutral", so the manual expression has time to show.
        next_change_ms_ = now_ms + expr_min_ms_ + (std::rand() % (expr_max_ms_ - expr_min_ms_ + 1U));
        return false;
    }
    if (next_change_ms_ != 0 && static_cast<int32_t>(now_ms - next_change_ms_) < 0) {
        return false;
    }
    if (expression_phase_) {
        expression_phase_ = false;
        next_change_ms_ = now_ms + neutral_min_ms_ + (std::rand() % (neutral_max_ms_ - neutral_min_ms_ + 1U));
        *command_out = "neutral";
        return true;
    }

    static const char* expressions[] = {
        "happy", "sad", "angry", "love", "surprised", "confused",
        "sleepy", "curious", "nervous", "knocked",
        "glee", "worried", "focused", "annoyed", "skeptic",
        "frustrated", "unimpressed", "suspicious", "squint",
        "furious", "scared", "awe",
        "joy", "serene", "squeeze", "blank", "sparkle"
    };
    const int count = static_cast<int>(sizeof(expressions) / sizeof(expressions[0]));
    int idx = std::rand() % count;
    if (idx == last_shuffle_index_) {
        idx = (idx + 1) % count;
    }
    last_shuffle_index_ = idx;
    expression_phase_ = true;
    next_change_ms_ = now_ms + expr_min_ms_ + (std::rand() % (expr_max_ms_ - expr_min_ms_ + 1U));
    *command_out = expressions[idx];
    return true;
}

}  // namespace pipo
