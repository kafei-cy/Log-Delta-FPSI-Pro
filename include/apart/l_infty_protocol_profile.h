#pragma once

#include "common/define.h"

#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <vector>

namespace log_delta::apart_l_infty::profile {

inline std::atomic<bool> g_enabled{false};
inline std::mutex g_output_mutex;

inline void setEnabled(bool enabled)
{
    g_enabled.store(enabled, std::memory_order_relaxed);
}

inline bool enabled()
{
    return g_enabled.load(std::memory_order_relaxed);
}

class PhaseTrace {
public:
    PhaseTrace(const char *protocol, u32 party)
        : active_(enabled()),
          protocol_(protocol),
          party_(party),
          role_(party == 0 ? "sender" : "receiver")
    {
        if (active_) {
            begin_ = Clock::now();
            last_ = begin_;
        }
    }

    void mark(const char *label)
    {
        if (!active_) {
            return;
        }

        const auto now = Clock::now();
        phases_.push_back({label,
                           elapsedMs(last_, now),
                           elapsedMs(begin_, now)});
        last_ = now;
    }

    void count(const char *label, u64 value)
    {
        if (!active_) {
            return;
        }

        counters_.push_back({label, value});
    }

    void measure(const char *label, double value)
    {
        if (!active_) {
            return;
        }

        measurements_.push_back({label, value});
    }

    void print() const
    {
        if (!active_) {
            return;
        }

        std::ostringstream out;
        out << std::fixed << std::setprecision(3);
        out << "[profile] " << protocol_ << " party=" << party_ << "(" << role_ << ")\n";
        for (const auto &counter : counters_) {
            out << "[profile]   " << std::left << std::setw(24) << counter.label
                << " value=" << std::right << counter.value
                << "\n";
        }
        for (const auto &measurement : measurements_) {
            out << "[profile]   " << std::left << std::setw(24) << measurement.label
                << " value=" << std::right << measurement.value
                << "\n";
        }
        for (const auto &phase : phases_) {
            out << "[profile]   " << std::left << std::setw(24) << phase.label
                << " diff_ms=" << std::right << std::setw(10) << phase.diff_ms
                << " total_ms=" << std::right << std::setw(10) << phase.total_ms
                << "\n";
        }

        std::lock_guard<std::mutex> lock(g_output_mutex);
        std::cout << out.str();
    }

private:
    using Clock = std::chrono::steady_clock;

    struct Phase {
        const char *label;
        double diff_ms;
        double total_ms;
    };

    struct Counter {
        const char *label;
        u64 value;
    };

    struct Measurement {
        const char *label;
        double value;
    };

    static double elapsedMs(Clock::time_point start, Clock::time_point end)
    {
        return std::chrono::duration<double, std::milli>(end - start).count();
    }

    bool active_ = false;
    const char *protocol_ = "";
    u32 party_ = 0;
    const char *role_ = "";
    Clock::time_point begin_;
    Clock::time_point last_;
    std::vector<Phase> phases_;
    std::vector<Counter> counters_;
    std::vector<Measurement> measurements_;
};

} // namespace log_delta::apart_l_infty::profile
