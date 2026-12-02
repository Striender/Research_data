#ifndef MEMORY_CLASS_H
#define MEMORY_CLASS_H

#include "champsim.h"
#include "block.h"

// CACHE ACCESS TYPE
#define LOAD      0
#define RFO       1
#define PREFETCH  2
#define WRITEBACK 3
#define LOAD_TRANSLATION 4
#define PREFETCH_TRANSLATION 5  //Requests coming from TLB prefetcher
#define TRANSLATION_FROM_L1D 6	//Translation requests coming to STLB when the translation of data prefetch request is missing in DTLB
#define NUM_TYPES 7

extern uint32_t tRP,  // Row Precharge (RP) latency
                tRCD, // Row address to Column address (RCD) latency
                tCAS; // Column Address Strobe (CAS) latency

extern uint64_t l2pf_access;

class MEMORY {
  public:
    // memory interface
    MEMORY *upper_level_icache[NUM_CPUS], *upper_level_dcache[NUM_CPUS], *lower_level, *extra_interface;

    // empty queues
    PACKET_QUEUE WQ{"EMPTY", 1}, RQ{"EMPTY", 1}, PQ{"EMPTY", 1}, MSHR{"EMPTY", 1};

    // functions
    virtual int  add_rq(PACKET *packet) = 0;
    virtual int  add_wq(PACKET *packet) = 0;
    virtual int  add_pq(PACKET *packet) = 0;
    virtual void return_data(PACKET *packet) = 0;
    virtual void operate() = 0;
    virtual void increment_WQ_FULL(uint64_t address) = 0;
    virtual uint32_t get_occupancy(uint8_t queue_type, uint64_t address) = 0;
    virtual uint32_t get_size(uint8_t queue_type, uint64_t address) = 0;

    // stats
    uint64_t ACCESS[NUM_TYPES], HIT[NUM_TYPES], MISS[NUM_TYPES], MSHR_MERGED[NUM_TYPES], STALL[NUM_TYPES], MSHR_FULL[NUM_TYPES];

    MEMORY() {
        for (uint32_t i=0; i<NUM_TYPES; i++) {
            ACCESS[i] = 0;
            HIT[i] = 0;
            MISS[i] = 0;
            MSHR_MERGED[i] = 0;
            STALL[i] = 0;
            MSHR_FULL[i] = 0;
        }
    }
};

class BANK_REQUEST {
  public:
    uint64_t cycle_available,
             address,
             full_addr;

    uint32_t open_row;

    uint8_t working,
            working_type,
            row_buffer_hit,
            drc_hit,
            is_write,
            is_read;

    int request_index;

#ifdef DRAM_ROW_MISS_PROOF
    // Proof attribution for RQ ROW_BUFFER_MISS
    uint8_t  open_source;                   // 0=none/cold, 1=RQ read, 2=WQ write, 3=mode-switch reset
    uint8_t  scheduled_miss_cause;          // 0=cold, 1=mode_switch, 2=write_clobber, 3=read_conflict
    uint8_t  scheduled_would_hit_last_read; // 1 if op_row == last_read_row when clobbered/reset
    uint8_t  scheduled_would_hit_pre_reset; // 1 if op_row == pre_reset_row when reset
    uint8_t  scheduled_is_read_reopen;      // 1 if op_row was already seen in ROI RQ reads
    uint64_t scheduled_reopen_gap;          // cycles since op_row was last read in ROI
    uint32_t last_read_row;                 // most recent RQ read row on this bank
    uint32_t pre_reset_row;                 // row before reset_remain_requests() closed bank
#endif

    BANK_REQUEST() {
        cycle_available = 0;
        address = 0;
        full_addr = 0;

        open_row = UINT32_MAX;

        working = 0;
        working_type = 0;
        row_buffer_hit = 0;
        drc_hit = 0;
        is_write = 0;
        is_read = 0;

        request_index = -1;

#ifdef DRAM_ROW_MISS_PROOF
        open_source = 0;
        scheduled_miss_cause = 0;
        scheduled_would_hit_last_read = 0;
        scheduled_would_hit_pre_reset = 0;
        scheduled_is_read_reopen = 0;
        scheduled_reopen_gap = 0;
        last_read_row = UINT32_MAX;
        pre_reset_row = UINT32_MAX;
#endif
    };
};

#endif
