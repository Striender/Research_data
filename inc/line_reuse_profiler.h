#ifndef LINE_REUSE_PROFILER_H
#define LINE_REUSE_PROFILER_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

struct LineProfile {
    uint64_t line_addr = 0;
    uint64_t total_accesses = 0;  // Total demands (hits + misses)
    uint64_t total_hits = 0;      // Cache hits (reuses)
    uint32_t insertion_count = 0; // Misses / fills
    uint32_t eviction_count = 0;
    uint64_t first_access_cycle = 0;
    uint64_t last_access_cycle = 0;

    // IP tracking (instruction pointers accessing this line)
    uint64_t last_ip = 0;
    std::unordered_map<uint64_t, uint32_t> ip_access_counts;

    // Eviction-to-reaccess tracking
    uint64_t last_eviction_cycle = 0;
    uint64_t total_evict_to_reuse_cycles = 0;
    uint64_t min_evict_to_reuse_cycles = UINT64_MAX;
    uint64_t max_evict_to_reuse_cycles = 0;
    uint32_t reaccess_after_eviction_count = 0;
};

// Profiler API called from cache events
void line_profile_hit(uint32_t cpu, uint64_t line_addr, uint64_t ip, uint64_t cycle);
void line_profile_miss(uint32_t cpu, uint64_t line_addr, uint64_t ip, uint64_t cycle);
void line_profile_eviction(uint32_t cpu, uint64_t line_addr, uint32_t reuses_in_this_stay, uint64_t cycle);
void line_profile_clear();
void line_profile_final_stats();

#endif // LINE_REUSE_PROFILER_H
