#include "cache.h"
#include "line_reuse_profiler.h"
#include "champsim.h"

#ifdef LINE_REUSE_PROFILE

#include <algorithm>
#include <cstdio>
#include <iomanip>
#include <iostream>
#include <unordered_map>
#include <vector>

static std::unordered_map<uint64_t, LineProfile> l1d_line_profiles;

void line_profile_hit(uint32_t cpu, uint64_t line_addr, uint64_t ip, uint64_t cycle)
{
    if (!warmup_complete[cpu])
        return;

    auto &p = l1d_line_profiles[line_addr];
    if (p.line_addr == 0) {
        p.line_addr = line_addr;
        p.first_access_cycle = cycle;
    }

    p.total_accesses++;
    p.total_hits++;
    p.last_access_cycle = cycle;
    p.last_ip = ip;
    p.ip_access_counts[ip]++;
}

void line_profile_miss(uint32_t cpu, uint64_t line_addr, uint64_t ip, uint64_t cycle)
{
    if (!warmup_complete[cpu])
        return;

    auto &p = l1d_line_profiles[line_addr];
    if (p.line_addr == 0) {
        p.line_addr = line_addr;
        p.first_access_cycle = cycle;
    }

    p.total_accesses++;
    p.insertion_count++;
    p.last_access_cycle = cycle;
    p.last_ip = ip;
    p.ip_access_counts[ip]++;

    // Check if this line was previously evicted and is now being re-accessed
    if (p.last_eviction_cycle > 0 && cycle >= p.last_eviction_cycle) {
        uint64_t gap = cycle - p.last_eviction_cycle;
        p.reaccess_after_eviction_count++;
        p.total_evict_to_reuse_cycles += gap;

        if (gap < p.min_evict_to_reuse_cycles)
            p.min_evict_to_reuse_cycles = gap;
        if (gap > p.max_evict_to_reuse_cycles)
            p.max_evict_to_reuse_cycles = gap;

        // Reset so subsequent hits or duplicate misses don't re-trigger this eviction gap
        p.last_eviction_cycle = 0;
    }
}

void line_profile_eviction(uint32_t cpu, uint64_t line_addr, uint32_t reuses_in_this_stay, uint64_t cycle)
{
    if (!warmup_complete[cpu])
        return;

    auto &p = l1d_line_profiles[line_addr];
    if (p.line_addr == 0) {
        p.line_addr = line_addr;
        p.first_access_cycle = cycle;
    }

    p.eviction_count++;
    p.last_eviction_cycle = cycle;
}

void line_profile_clear()
{
    l1d_line_profiles.clear();
}

static void get_ip_stats(const std::unordered_map<uint64_t, uint32_t> &ip_map,
                         uint64_t &top_ip, uint32_t &top_ip_count, size_t &num_unique_ips)
{
    top_ip = 0;
    top_ip_count = 0;
    num_unique_ips = ip_map.size();
    for (const auto &kv : ip_map) {
        if (kv.second > top_ip_count) {
            top_ip_count = kv.second;
            top_ip = kv.first;
        }
    }
}

void line_profile_final_stats()
{
    uint64_t total_unique_lines = l1d_line_profiles.size();
    if (total_unique_lines == 0)
        return;

    uint64_t zero_reuse_lines = 0;
    uint64_t low_reuse_lines = 0;     // 1 - 3 hits
    uint64_t med_reuse_lines = 0;     // 4 - 15 hits
    uint64_t high_reuse_lines = 0;    // 16+ hits
    uint64_t total_l1d_accesses = 0;
    uint64_t total_l1d_hits = 0;
    uint64_t thrashing_lines_count = 0;
    uint64_t sum_evict_to_reuse_cycles = 0;
    uint64_t total_evict_reaccesses = 0;

    std::vector<const LineProfile *> sorted_by_hits;
    std::vector<const LineProfile *> sorted_by_thrashing;
    sorted_by_hits.reserve(total_unique_lines);
    sorted_by_thrashing.reserve(total_unique_lines);

    for (const auto &kv : l1d_line_profiles) {
        const auto &p = kv.second;
        total_l1d_accesses += p.total_accesses;
        total_l1d_hits += p.total_hits;

        if (p.total_hits == 0)
            zero_reuse_lines++;
        else if (p.total_hits <= 3)
            low_reuse_lines++;
        else if (p.total_hits <= 15)
            med_reuse_lines++;
        else
            high_reuse_lines++;

        if (p.reaccess_after_eviction_count > 0) {
            thrashing_lines_count++;
            sum_evict_to_reuse_cycles += p.total_evict_to_reuse_cycles;
            total_evict_reaccesses += p.reaccess_after_eviction_count;
        }

        sorted_by_hits.push_back(&p);
        sorted_by_thrashing.push_back(&p);
    }

    std::sort(sorted_by_hits.begin(), sorted_by_hits.end(), [](const LineProfile *a, const LineProfile *b) {
        return a->total_hits > b->total_hits;
    });

    std::sort(sorted_by_thrashing.begin(), sorted_by_thrashing.end(), [](const LineProfile *a, const LineProfile *b) {
        if (a->reaccess_after_eviction_count != b->reaccess_after_eviction_count)
            return a->reaccess_after_eviction_count > b->reaccess_after_eviction_count;
        if (a->eviction_count != b->eviction_count)
            return a->eviction_count > b->eviction_count;
        return a->total_hits > b->total_hits;
    });

    std::cout << "\n=================================================================================================================\n";
    std::cout << "                                     L1D LINE LIFECYCLE & CONTINUITY PROFILE                                     \n";
    std::cout << "=================================================================================================================\n";
    std::cout << "Total Unique Lines Touched in ROI: " << total_unique_lines
              << " (" << (total_unique_lines * 64.0 / 1024.0) << " KB footprint)\n";
    std::cout << "Total Load Demands (Accesses):     " << total_l1d_accesses
              << " | Total Hits (Reuses): " << total_l1d_hits
              << " (Hit Rate: " << std::fixed << std::setprecision(2) << (total_l1d_accesses > 0 ? (total_l1d_hits * 100.0 / total_l1d_accesses) : 0.0) << "%)\n";
    std::cout << "  - Zero-Reuse Lines (Single-Use):  " << zero_reuse_lines
              << " (" << (zero_reuse_lines * 100.0 / total_unique_lines) << "%)\n";
    std::cout << "  - Low-Reuse Lines (1-3 hits):     " << low_reuse_lines
              << " (" << (low_reuse_lines * 100.0 / total_unique_lines) << "%)\n";
    std::cout << "  - Med-Reuse Lines (4-15 hits):    " << med_reuse_lines
              << " (" << (med_reuse_lines * 100.0 / total_unique_lines) << "%)\n";
    std::cout << "  - High-Reuse Lines (16+ hits):    " << high_reuse_lines
              << " (" << (high_reuse_lines * 100.0 / total_unique_lines) << "%)\n";
    std::cout << "Lines Evicted & Re-Accessed (Thrashing): " << thrashing_lines_count
              << " (" << (thrashing_lines_count * 100.0 / total_unique_lines) << "%)\n";
    if (total_evict_reaccesses > 0) {
        std::cout << "  - Overall Avg Eviction-to-Reaccess Latency: "
                  << (sum_evict_to_reuse_cycles / total_evict_reaccesses) << " cycles\n";
    }
    std::cout << "=================================================================================================================\n";

    // Table 1: All Reused Lines
    std::cout << "\n--- ALL REUSED LINES (Continuously Accessed Working Set) ---\n";
    std::cout << std::left << std::setw(6)  << "Rank"
              << std::setw(20) << "Line Address"
              << std::setw(18) << "Top Load IP"
              << std::setw(7)  << "#IPs"
              << std::setw(12) << "Accesses"
              << std::setw(12) << "Total Hits"
              << std::setw(11) << "Evictions"
              << std::setw(9)  << "Re-acc"
              << std::setw(16) << "Avg Gap (cyc)"
              << std::setw(16) << "Min Gap (cyc)" << "\n";
    std::cout << std::string(127, '-') << "\n";

    size_t shown_top = 0;
    for (size_t i = 0; i < sorted_by_hits.size(); ++i) {
        const auto *p = sorted_by_hits[i];
        if (p->total_hits == 0)
            break; // Stop at zero-reuse lines (sorted descending by hits)

        shown_top++;
        uint64_t top_ip = 0;
        uint32_t top_ip_count = 0;
        size_t num_unique_ips = 0;
        get_ip_stats(p->ip_access_counts, top_ip, top_ip_count, num_unique_ips);

        char addr_buf[24], ip_buf[24];
        std::snprintf(addr_buf, sizeof(addr_buf), "0x%lx", (unsigned long)(p->line_addr << 6));
        std::snprintf(ip_buf, sizeof(ip_buf), "0x%lx", (unsigned long)top_ip);

        std::string avg_gap_str = (p->reaccess_after_eviction_count > 0)
                                      ? std::to_string(p->total_evict_to_reuse_cycles / p->reaccess_after_eviction_count)
                                      : "N/A (No Evict)";
        std::string min_gap_str = (p->reaccess_after_eviction_count > 0)
                                      ? std::to_string(p->min_evict_to_reuse_cycles)
                                      : "N/A";

        std::cout << std::left << std::setw(6)  << shown_top
                  << std::setw(20) << addr_buf
                  << std::setw(18) << ip_buf
                  << std::setw(7)  << num_unique_ips
                  << std::setw(12) << p->total_accesses
                  << std::setw(12) << p->total_hits
                  << std::setw(11) << p->eviction_count
                  << std::setw(9)  << p->reaccess_after_eviction_count
                  << std::setw(16) << avg_gap_str
                  << std::setw(16) << min_gap_str << "\n";
    }
    std::cout << "Total Reused Lines Displayed: " << shown_top << "\n";

    // Table 2: All Prematurely Evicted & Re-Accessed Lines (Cache Thrashing Candidates)
    std::cout << "\n--- ALL PREMATURELY EVICTED & RE-ACCESSED LINES (High Thrashing) ---\n";
    std::cout << std::left << std::setw(6)  << "Rank"
              << std::setw(20) << "Line Address"
              << std::setw(18) << "Top Load IP"
              << std::setw(7)  << "#IPs"
              << std::setw(11) << "Evictions"
              << std::setw(9)  << "Re-acc"
              << std::setw(12) << "Accesses"
              << std::setw(12) << "Total Hits"
              << std::setw(16) << "Avg Gap (cyc)"
              << std::setw(16) << "Min Gap (cyc)" << "\n";
    std::cout << std::string(127, '-') << "\n";

    size_t shown_evict = 0;
    for (size_t i = 0; i < sorted_by_thrashing.size(); ++i) {
        const auto *p = sorted_by_thrashing[i];
        if (p->eviction_count == 0 || p->reaccess_after_eviction_count == 0)
            continue;

        shown_evict++;
        uint64_t top_ip = 0;
        uint32_t top_ip_count = 0;
        size_t num_unique_ips = 0;
        get_ip_stats(p->ip_access_counts, top_ip, top_ip_count, num_unique_ips);

        char addr_buf[24], ip_buf[24];
        std::snprintf(addr_buf, sizeof(addr_buf), "0x%lx", (unsigned long)(p->line_addr << 6));
        std::snprintf(ip_buf, sizeof(ip_buf), "0x%lx", (unsigned long)top_ip);

        std::string avg_gap_str = std::to_string(p->total_evict_to_reuse_cycles / p->reaccess_after_eviction_count);
        std::string min_gap_str = std::to_string(p->min_evict_to_reuse_cycles);

        std::cout << std::left << std::setw(6)  << shown_evict
                  << std::setw(20) << addr_buf
                  << std::setw(18) << ip_buf
                  << std::setw(7)  << num_unique_ips
                  << std::setw(11) << p->eviction_count
                  << std::setw(9)  << p->reaccess_after_eviction_count
                  << std::setw(12) << p->total_accesses
                  << std::setw(12) << p->total_hits
                  << std::setw(16) << avg_gap_str
                  << std::setw(16) << min_gap_str << "\n";
    }
    std::cout << "Total Thrashing Lines Displayed: " << shown_evict << "\n";
    std::cout << "=================================================================================================================\n\n";
}

#else

void line_profile_hit(uint32_t, uint64_t, uint64_t, uint64_t) {}
void line_profile_miss(uint32_t, uint64_t, uint64_t, uint64_t) {}
void line_profile_eviction(uint32_t, uint64_t, uint32_t, uint64_t) {}
void line_profile_clear() {}
void line_profile_final_stats() {}

#endif
