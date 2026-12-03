#include "reuse_distance.h"
#include "cache.h"
#include "memory_class.h"

#include <cstdint>
#include <ext/pb_ds/assoc_container.hpp>
#include <ext/pb_ds/tree_policy.hpp>
#include <iomanip>
#include <iostream>
#include <unordered_map>

using namespace __gnu_pbds;

static const int64_t COLD_MISS_RD = -1;

// Ordered set of active access timestamps (descending order: newest timestamp at rank 0).
// order_of_key(old_ts) returns exact number of distinct lines accessed more recently than old_ts.
using TimestampTree = tree<uint64_t, null_type, std::greater<uint64_t>, rb_tree_tag, tree_order_statistics_node_update>;

struct PerLineSummary {
    uint64_t total_unique_lines = 0;
    uint64_t never_reused_lines = 0;
    uint64_t reused_lines = 0;
    uint64_t avg_short_lines = 0;
    uint64_t avg_long_lines = 0;
};

class ReuseDistanceTracker {
  public:
    uint64_t access_count = 0;
    uint64_t cold_count = 0;

    int64_t access(uint64_t line_addr, uint32_t num_set, uint32_t num_way)
    {
        uint32_t set_mask = (1U << lg2(num_set)) - 1;
        uint32_t set = line_addr & set_mask;
        SetState &set_state = set_states[set];

        access_count++;

        auto it = set_state.lines.find(line_addr);

        // First time this line is accessed in ROI: cold access
        if (it == set_state.lines.end()) {
            cold_count++;
            uint64_t ts = ++set_state.time_counter;
            set_state.active_timestamps.insert(ts);

            LineStats ls;
            ls.last_ts = ts;
            set_state.lines.emplace(line_addr, ls);
            return COLD_MISS_RD;
        }

        LineStats &ls = it->second;
        int64_t rd = 0;

        // Fast-path for immediate back-to-back MRU re-access (rd == 0)
        if (ls.last_ts != set_state.time_counter) {
            rd = static_cast<int64_t>(set_state.active_timestamps.order_of_key(ls.last_ts));
            set_state.active_timestamps.erase(ls.last_ts);
            uint64_t ts = ++set_state.time_counter;
            set_state.active_timestamps.insert(ts);
            ls.last_ts = ts;
        }

        // Update per-line average accumulators
        ls.reuse_count++;
        ls.sum_rd += static_cast<uint64_t>(rd);

        return rd;
    }

    void accumulate_per_line_summary(PerLineSummary &out, uint32_t num_way) const
    {
        for (const auto &set_kv : set_states) {
            for (const auto &line_kv : set_kv.second.lines) {
                const LineStats &ls = line_kv.second;
                out.total_unique_lines++;

                if (ls.reuse_count == 0) {
                    out.never_reused_lines++;
                    continue;
                }

                out.reused_lines++;
                double avg_rd = static_cast<double>(ls.sum_rd) / static_cast<double>(ls.reuse_count);
                if (avg_rd < static_cast<double>(num_way))
                    out.avg_short_lines++;
                else
                    out.avg_long_lines++;
            }
        }
    }

    void clear()
    {
        access_count = 0;
        cold_count = 0;
        set_states.clear();
    }

  private:
    struct LineStats {
        uint64_t last_ts = 0;
        uint64_t reuse_count = 0;
        uint64_t sum_rd = 0;
    };

    struct SetState {
        uint64_t time_counter = 0;
        TimestampTree active_timestamps;
        std::unordered_map<uint64_t, LineStats> lines;
    };

    std::unordered_map<uint32_t, SetState> set_states;
};

static ReuseDistanceTracker l1d_tracker[NUM_CPUS];
static ReuseDistanceTracker l2c_tracker[NUM_CPUS];

static void record_access(ReuseDistanceTracker tracker[], uint32_t cpu, uint64_t addr, uint8_t type, uint32_t num_set, uint32_t num_way)
{
    if (type == PREFETCH)
        return;

    uint64_t line_addr = addr >> LOG2_BLOCK_SIZE;
    tracker[cpu].access(line_addr, num_set, num_way);
}

static void print_bins(const char *name, const char *way_name, uint64_t cold_count, const PerLineSummary &pl)
{
    auto pct = [](double num, double den) -> double {
        return den > 0.0 ? (100.0 * num / den) : 0.0;
    };

    // Note: The printed short/long counts represent per-line average reuse distance
    // (each reused unique cache line is classified once using avg_rd = sum_rd / reuse_count).
    std::cout << "==============================================" << std::endl;
    std::cout << name << " Cold misses: " << cold_count << std::endl;
    std::cout << std::fixed << std::setprecision(2);
    std::cout << "Never-reused lines (1 access): " << pl.never_reused_lines
              << " (" << pct(pl.never_reused_lines, pl.total_unique_lines) << "%)" << std::endl;
    std::cout << "Reused unique lines (2+ accesses): " << pl.reused_lines
              << " (" << pct(pl.reused_lines, pl.total_unique_lines) << "%)" << std::endl;
    std::cout << std::defaultfloat;
    std::cout << name << " reuse distance bin frequency table" << std::endl;
    std::cout << "reuse_distance_bin,frequency" << std::endl;
    std::cout << "short[0-" << way_name << ")," << pl.avg_short_lines << std::endl;
    std::cout << "long[" << way_name << "+]," << pl.avg_long_lines << std::endl;
}

void reuse_distance_access(uint32_t cpu, uint64_t addr, uint8_t type)
{
    record_access(l1d_tracker, cpu, addr, type, L1D_SET, L1D_WAY);
}

void reuse_distance_l2c_access(uint32_t cpu, uint64_t addr, uint8_t type)
{
    record_access(l2c_tracker, cpu, addr, type, L2C_SET, L2C_WAY);
}

void reuse_distance_clear()
{
    for (uint32_t cpu = 0; cpu < NUM_CPUS; cpu++) {
        l1d_tracker[cpu].clear();
        l2c_tracker[cpu].clear();
    }
}

void reuse_distance_final_stats()
{
    uint64_t l1d_cold = 0;
    uint64_t l2c_cold = 0;
    PerLineSummary l1d_pl;
    PerLineSummary l2c_pl;

    for (uint32_t cpu = 0; cpu < NUM_CPUS; cpu++) {
        l1d_cold += l1d_tracker[cpu].cold_count;
        l2c_cold += l2c_tracker[cpu].cold_count;
        l1d_tracker[cpu].accumulate_per_line_summary(l1d_pl, L1D_WAY);
        l2c_tracker[cpu].accumulate_per_line_summary(l2c_pl, L2C_WAY);
    }

    print_bins("L1D", "L1D_WAY", l1d_cold, l1d_pl);
    print_bins("L2C", "L2C_WAY", l2c_cold, l2c_pl);
}
