#ifndef DRAM_H
#define DRAM_H

#include "memory_class.h"

#ifdef DRAM_ROW_MISS_PROOF
#include <unordered_map>
#include <unordered_set>
#endif

// DRAM configuration
#define DRAM_CHANNEL_WIDTH 8 // 8B
#define DRAM_WQ_SIZE 64
#define DRAM_RQ_SIZE 64

#define tRP_DRAM_NANOSECONDS  12.5
#define tRCD_DRAM_NANOSECONDS 12.5
#define tCAS_DRAM_NANOSECONDS 12.5

// the data bus must wait this amount of time when switching between reads and writes, and vice versa
#define DRAM_DBUS_TURN_AROUND_TIME ((15*CPU_FREQ)/2000) // 7.5 ns 
extern uint32_t DRAM_MTPS, DRAM_DBUS_RETURN_TIME;

// these values control when to send out a burst of writes
#define DRAM_WRITE_HIGH_WM    ((DRAM_WQ_SIZE*7)>>3) // 7/8th
#define DRAM_WRITE_LOW_WM     ((DRAM_WQ_SIZE*3)>>2) // 6/8th
#define MIN_DRAM_WRITES_PER_SWITCH (DRAM_WQ_SIZE*1/4)

// DRAM
class MEMORY_CONTROLLER : public MEMORY {
  public:
    const string NAME;

    DRAM_ARRAY dram_array[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];
    uint64_t dbus_cycle_available[DRAM_CHANNELS], dbus_cycle_congested[DRAM_CHANNELS], dbus_congested[NUM_TYPES+1][NUM_TYPES+1];
    uint64_t bank_cycle_available[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];
    uint8_t  do_write, write_mode[DRAM_CHANNELS]; 
    uint32_t processed_writes, scheduled_reads[DRAM_CHANNELS], scheduled_writes[DRAM_CHANNELS];
    int fill_level;

    // Access-sampled DRAM queue occupancy during the region of interest (ROI).
    // Each sum accumulates occupancy only when a new DRAM queue entry is accepted.
    uint64_t rq_occupancy_sum[DRAM_CHANNELS], wq_occupancy_sum[DRAM_CHANNELS];
    uint64_t queue_occupancy_sum[DRAM_CHANNELS];
    uint64_t rq_occupancy_samples[DRAM_CHANNELS], wq_occupancy_samples[DRAM_CHANNELS];
    uint64_t queue_occupancy_samples[DRAM_CHANNELS];

    BANK_REQUEST bank_request[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];

#ifdef DRAM_ROW_MISS_PROOF
    // Exact mutually-exclusive attribution of RQ ROW_BUFFER_MISS (sums to RQ.ROW_BUFFER_MISS)
    uint64_t rq_miss_cold[DRAM_CHANNELS];
    uint64_t rq_miss_mode_switch[DRAM_CHANNELS];
    uint64_t rq_miss_write_clobber[DRAM_CHANNELS];
    uint64_t rq_miss_read_conflict[DRAM_CHANNELS];

    // Causal sub-proof counters
    uint64_t rq_miss_mode_switch_would_hit_last_read[DRAM_CHANNELS];
    uint64_t rq_miss_mode_switch_would_hit_pre_reset[DRAM_CHANNELS];
    uint64_t rq_miss_write_clobber_broke_read_hit[DRAM_CHANNELS];
    uint64_t rq_miss_read_conflict_reopen[DRAM_CHANNELS];
    uint64_t rq_miss_any_reopen[DRAM_CHANNELS];
    uint64_t rq_reopen_gap_sum[DRAM_CHANNELS];
    uint64_t rq_reopen_gap_count[DRAM_CHANNELS];
    uint64_t rq_same_row_in_queue_at_miss_sum[DRAM_CHANNELS];
    uint64_t rq_miss_schedule_samples[DRAM_CHANNELS];

    // Per-activation read run length tracking (how many RQ hits before row closes)
    uint64_t rq_current_run_hits[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];
    uint8_t  rq_has_active_run[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];
    uint64_t rq_run_bins[DRAM_CHANNELS][4]; // 0=0 hits, 1=1-3 hits, 2=4-15 hits, 3=16+ hits
    uint64_t rq_run_total_activations[DRAM_CHANNELS];

    std::unordered_set<uint32_t> read_rows_seen[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];
    std::unordered_map<uint32_t, uint64_t> row_last_read_cycle[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS];
#endif

    // queues
    PACKET_QUEUE WQ[DRAM_CHANNELS], RQ[DRAM_CHANNELS];

    // constructor
    MEMORY_CONTROLLER(string v1) : NAME (v1) {
        for (uint32_t i=0; i<NUM_TYPES+1; i++) {
            for (uint32_t j=0; j<NUM_TYPES+1; j++) {
                dbus_congested[i][j] = 0;
            }
        }
        do_write = 0;
        processed_writes = 0;
        for (uint32_t i=0; i<DRAM_CHANNELS; i++) {
            dbus_cycle_available[i] = 0;
            dbus_cycle_congested[i] = 0;
            write_mode[i] = 0;
            scheduled_reads[i] = 0;
            scheduled_writes[i] = 0;
            rq_occupancy_sum[i] = 0;
            wq_occupancy_sum[i] = 0;
            queue_occupancy_sum[i] = 0;
            rq_occupancy_samples[i] = 0;
            wq_occupancy_samples[i] = 0;
            queue_occupancy_samples[i] = 0;

            for (uint32_t j=0; j<DRAM_RANKS; j++) {
                for (uint32_t k=0; k<DRAM_BANKS; k++)
                    bank_cycle_available[i][j][k] = 0;
            }

            WQ[i].NAME = "DRAM_WQ" + to_string(i);
            WQ[i].SIZE = DRAM_WQ_SIZE;
            WQ[i].entry = new PACKET [DRAM_WQ_SIZE];

            RQ[i].NAME = "DRAM_RQ" + to_string(i);
            RQ[i].SIZE = DRAM_RQ_SIZE;
            RQ[i].entry = new PACKET [DRAM_RQ_SIZE];
        }

        fill_level = FILL_DRAM;

#ifdef DRAM_ROW_MISS_PROOF
        reset_dram_proof_stats();
#endif
    };

    // destructor
    ~MEMORY_CONTROLLER() {

    };

    // functions
    int  add_rq(PACKET *packet),
         add_wq(PACKET *packet),
         add_pq(PACKET *packet);

    void return_data(PACKET *packet),
         operate(),
         increment_WQ_FULL(uint64_t address);

    uint32_t get_occupancy(uint8_t queue_type, uint64_t address),
             get_size(uint8_t queue_type, uint64_t address);

    void schedule(PACKET_QUEUE *queue), process(PACKET_QUEUE *queue),
         update_schedule_cycle(PACKET_QUEUE *queue),
         update_process_cycle(PACKET_QUEUE *queue),
         reset_remain_requests(PACKET_QUEUE *queue, uint32_t channel),
	 print_DRAM_busy_stats(),
         reset_queue_occupancy_stats();
#ifdef DRAM_ROW_MISS_PROOF
    void reset_dram_proof_stats(),
         print_dram_proof_stats();
#endif

    uint32_t dram_get_channel(uint64_t address),
             dram_get_rank   (uint64_t address),
             dram_get_bank   (uint64_t address),
             dram_get_row    (uint64_t address),
             dram_get_column (uint64_t address),
             drc_check_hit (uint64_t address, uint32_t cpu, uint32_t channel, uint32_t rank, uint32_t bank, uint32_t row);

    uint64_t get_bank_earliest_cycle();

    int check_dram_queue(PACKET_QUEUE *queue, PACKET *packet);
};

#endif
