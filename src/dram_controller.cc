#include "dram_controller.h"

// initialized in main.cc
uint32_t DRAM_MTPS, DRAM_DBUS_RETURN_TIME,
         tRP, tRCD, tCAS;


//Neelu: Adding variables for DRAM busy stats. 
//read_or_write only valid if channel busy is true. last_toggle_ccc contains the current_core_cycle of the last instant when channel_busy was modified. 
uint8_t channel_bank_busy[DRAM_CHANNELS] = {0}, read_or_write[DRAM_CHANNELS] = {0};
uint64_t last_bank_busy_ccc[DRAM_CHANNELS][NUM_CPUS] = {0}, last_bank_busy_cpu[DRAM_CHANNELS] = {0}, sum_cycles_read[DRAM_CHANNELS] = {0}, sum_cycles_write[DRAM_CHANNELS] = {0};

uint64_t banks_busy_read_cycles[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS+1] = {0}, banks_busy_write_cycles[DRAM_CHANNELS][DRAM_RANKS][DRAM_BANKS+1] = {0};
//Neelu: Done adding variables for DRAM busy stats.

void MEMORY_CONTROLLER::reset_queue_occupancy_stats()
{
    for (uint32_t channel = 0; channel < DRAM_CHANNELS; channel++) {
        rq_occupancy_sum[channel] = 0;
        wq_occupancy_sum[channel] = 0;
        rq_occupancy_samples[channel] = 0;
        wq_occupancy_samples[channel] = 0;
        queue_occupancy_samples[channel] = 0;
    }
}

void MEMORY_CONTROLLER::reset_remain_requests(PACKET_QUEUE *queue, uint32_t channel)
{
    for (uint32_t i=0; i<queue->SIZE; i++) {
        if (queue->entry[i].scheduled) {

            uint64_t op_addr = queue->entry[i].address;
            uint32_t op_cpu = queue->entry[i].cpu,
                     op_channel = dram_get_channel(op_addr), 
                     op_rank = dram_get_rank(op_addr), 
                     op_bank = dram_get_bank(op_addr), 
                     op_row = dram_get_row(op_addr);

#ifdef DEBUG_PRINT
            //uint32_t op_column = dram_get_column(op_addr);
#endif

            // update open row
            if ((bank_request[op_channel][op_rank][op_bank].cycle_available - tCAS) <= current_core_cycle[op_cpu])
                bank_request[op_channel][op_rank][op_bank].open_row = op_row;
            else {
#ifdef DRAM_ROW_MISS_PROOF
                bank_request[op_channel][op_rank][op_bank].pre_reset_row = op_row;
                bank_request[op_channel][op_rank][op_bank].open_source = 3;
#endif
                bank_request[op_channel][op_rank][op_bank].open_row = UINT32_MAX;
            }

            // this bank is ready for another DRAM request
            bank_request[op_channel][op_rank][op_bank].request_index = -1;
            bank_request[op_channel][op_rank][op_bank].row_buffer_hit = 0;
#ifdef DRAM_ROW_MISS_PROOF
            bank_request[op_channel][op_rank][op_bank].scheduled_miss_cause = 0;
            bank_request[op_channel][op_rank][op_bank].scheduled_would_hit_last_read = 0;
            bank_request[op_channel][op_rank][op_bank].scheduled_would_hit_pre_reset = 0;
            bank_request[op_channel][op_rank][op_bank].scheduled_is_read_reopen = 0;
            bank_request[op_channel][op_rank][op_bank].scheduled_reopen_gap = 0;
#endif
            bank_request[op_channel][op_rank][op_bank].working = 0;
            bank_request[op_channel][op_rank][op_bank].cycle_available = current_core_cycle[op_cpu];
            if (bank_request[op_channel][op_rank][op_bank].is_write) {
                scheduled_writes[channel]--;
                bank_request[op_channel][op_rank][op_bank].is_write = 0;
            }
            else if (bank_request[op_channel][op_rank][op_bank].is_read) {
                scheduled_reads[channel]--;
                bank_request[op_channel][op_rank][op_bank].is_read = 0;
            }

            queue->entry[i].scheduled = 0;
            queue->entry[i].event_cycle = current_core_cycle[op_cpu];

            DP ( if (warmup_complete[op_cpu]) {
            cout << queue->NAME << " instr_id: " << queue->entry[i].instr_id << " swrites: " << scheduled_writes[channel] << " sreads: " << scheduled_reads[channel] << endl; });

        }
    }
    
    update_schedule_cycle(&RQ[channel]);
    update_schedule_cycle(&WQ[channel]);
    update_process_cycle(&RQ[channel]);
    update_process_cycle(&WQ[channel]);

#ifdef SANITY_CHECK
    if (queue->is_WQ) {
        if (scheduled_writes[channel] != 0)
            assert(0);
    }
    else {
        if (scheduled_reads[channel] != 0)
            assert(0);
    }
#endif
}

void MEMORY_CONTROLLER::operate()
{

   
	//Neelu: Capturing DRAM busy stats.
	if(all_warmup_complete >= NUM_CPUS)
	//if(warmup_complete[0])
	{	
		uint8_t bank_busy_in_this_iter = 0;
		for (uint32_t i=0; i<DRAM_CHANNELS; i++) {
			if(bank_busy_in_this_iter)
				break;
			for (uint32_t j=0; j<DRAM_RANKS; j++) {	
				if(bank_busy_in_this_iter)
					break;
				int num_of_banks_busy = 0;
				for (uint32_t k=0; k<DRAM_BANKS; k++) {
					if(bank_request[i][j][k].working)
					{
						num_of_banks_busy++;
						/*if(bank_request[i][j][k].is_read)
						{
							sum_cycles_read[i]++;
							break;
						}
						else if(bank_request[i][j][k].is_write)
						{
							sum_cycles_write[i]++;
							break;
						}*/
						
						//Bank is busy.
						bank_busy_in_this_iter = 1;
						
						/*cout << "Bank busy: " << unsigned(bank_request[i][j][k].working) << ", read: " << unsigned(bank_request[i][j][k].is_read) << ", write: " << unsigned(bank_request[i][j][k].is_write) << " write_mode: " << unsigned(write_mode[i]) << endl;

						if(!channel_bank_busy[i])
						{
							channel_bank_busy[i] = 1;
							if(bank_request[i][j][k].is_read)
								read_or_write[i] = 0;
							else if(bank_request[i][j][k].is_write)
								read_or_write[i] = 1;
							else
								assert(0);

							//Note down the corresponding cpu.
							if(read_or_write[i] == 0)
								last_bank_busy_cpu[i] = RQ[i].entry[bank_request[i][j][k].request_index].cpu;
							else if(read_or_write[i] == 1)
								last_bank_busy_cpu[i] = WQ[i].entry[bank_request[i][j][k].request_index].cpu;
							else
								assert(0);

							//Note ccc for all CPUs.
							for(int temp_cpu = 0; temp_cpu < NUM_CPUS; temp_cpu++)
								last_bank_busy_ccc[i][temp_cpu] = current_core_cycle[temp_cpu];
								
						}
						else
						{
							//If channel_bank_busy is already set, update request cpu
							if(bank_request[i][j][k].is_read && !read_or_write[i])
							{
								//Capture cycles for write and update read_or_write.
								//sum_cycles_write[i] += current_core_cycle[last_bank_busy_cpu[i]] - last_bank_busy_ccc[i][last_bank_busy_cpu[i]];
								read_or_write[i] = 0;
								for(int temp_cpu = 0; temp_cpu < NUM_CPUS; temp_cpu++)
									last_bank_busy_ccc[i][temp_cpu] = current_core_cycle[temp_cpu];
							}
                                                        else if(bank_request[i][j][k].is_write && !read_or_write[i])
							{
								//sum_cycles_read[i] += current_core_cycle[last_bank_busy_cpu[i]] - last_bank_busy_ccc[i][last_bank_busy_cpu[i]];	
                                                                read_or_write[i] = 1;
								for(int temp_cpu = 0; temp_cpu < NUM_CPUS; temp_cpu++)
									last_bank_busy_ccc[i][temp_cpu] = current_core_cycle[temp_cpu];
							}

                                                        //Note down the corresponding cpu.
                                                        if(read_or_write[i] == 0)
                                                                last_bank_busy_cpu[i] = RQ[i].entry[bank_request[i][j][k].request_index].cpu;
                                                        else if(read_or_write[i] == 1)
                                                                last_bank_busy_cpu[i] = 
                                                                [i].entry[bank_request[i][j][k].request_index].cpu;
                                                        else
                                                                assert(0);
	


						}
						break;*/
					}
				}
				//if(num_of_banks_busy == 0)
				//	cout << "curr core cycle: " << current_core_cycle[0] << endl;
				if(write_mode[i])
					banks_busy_write_cycles[i][j][num_of_banks_busy]++;
				else
					banks_busy_read_cycles[i][j][num_of_banks_busy]++;
				//cout << "curr core cycle: " << current_core_cycle[0] << " num_of_banks_busy: " << num_of_banks_busy << endl; 
			}
		}
		/*if(!bank_busy_in_this_iter)
		{
			//Check if channel bank busy if set or not.
			for (uint32_t i=0; i<DRAM_CHANNELS; i++) 
			{
				if(channel_bank_busy[i])
                                {
	                                channel_bank_busy[i] = 0;
                                        if(!read_or_write[i])
                              	        	sum_cycles_read[i] += current_core_cycle[last_bank_busy_cpu[i]] - last_bank_busy_ccc[i][last_bank_busy_cpu[i]];
					else if(read_or_write[i])
                                        	sum_cycles_write[i] += current_core_cycle[last_bank_busy_cpu[i]] - last_bank_busy_ccc[i][last_bank_busy_cpu[i]];
					else
                                                assert(0);
                                }

			}	
		}*/			
	}

	//Neelu: Done capturing DRAM busy stats.


    for (uint32_t i=0; i<DRAM_CHANNELS; i++) {
        //if ((write_mode[i] == 0) && (WQ[i].occupancy >= DRAM_WRITE_HIGH_WM)) {
      if ((write_mode[i] == 0) && ((WQ[i].occupancy >= DRAM_WRITE_HIGH_WM) || ((RQ[i].occupancy == 0) && (WQ[i].occupancy > 0)))) { // use idle cycles to perform writes
            write_mode[i] = 1;
            do_write++;
            // reset scheduled RQ requests
            reset_remain_requests(&RQ[i], i);
            // add data bus turn-around time
            dbus_cycle_available[i] += DRAM_DBUS_TURN_AROUND_TIME;
        } else if (write_mode[i]) {

            if (WQ[i].occupancy == 0)
                write_mode[i] = 0;
            else if (RQ[i].occupancy && (WQ[i].occupancy < DRAM_WRITE_LOW_WM))
                write_mode[i] = 0;

            if (write_mode[i] == 0) {
                // reset scheduled WQ requests
                reset_remain_requests(&WQ[i], i);
                // add data bus turnaround time
                dbus_cycle_available[i] += DRAM_DBUS_TURN_AROUND_TIME;
            }
        }

        // handle write
        // schedule new entry
        if (write_mode[i] && (WQ[i].next_schedule_index < WQ[i].SIZE)) {
            if (WQ[i].next_schedule_cycle <= current_core_cycle[WQ[i].entry[WQ[i].next_schedule_index].cpu])
                schedule(&WQ[i]);
        }

        // process DRAM requests
        if (write_mode[i] && (WQ[i].next_process_index < WQ[i].SIZE)) {
            if (WQ[i].next_process_cycle <= current_core_cycle[WQ[i].entry[WQ[i].next_process_index].cpu])
                process(&WQ[i]);
        }

        // handle read
        // schedule new entry
        if ((write_mode[i] == 0) && (RQ[i].next_schedule_index < RQ[i].SIZE)) {
            if (RQ[i].next_schedule_cycle <= current_core_cycle[RQ[i].entry[RQ[i].next_schedule_index].cpu])
                schedule(&RQ[i]);
        }

        // process DRAM requests
        if ((write_mode[i] == 0) && (RQ[i].next_process_index < RQ[i].SIZE)) {
            if (RQ[i].next_process_cycle <= current_core_cycle[RQ[i].entry[RQ[i].next_process_index].cpu])
                process(&RQ[i]);
        }
    }
}

void MEMORY_CONTROLLER::schedule(PACKET_QUEUE *queue)
{
    uint64_t read_addr;
    uint32_t read_channel, read_rank, read_bank, read_row;
    uint8_t  row_buffer_hit = 0;

    int oldest_index = -1;
    uint64_t oldest_cycle = UINT64_MAX;

    // first, search for the oldest open row hit
    for (uint32_t i=0; i<queue->SIZE; i++) {

        // already scheduled
        if (queue->entry[i].scheduled) 
            continue;

        // empty entry
        read_addr = queue->entry[i].address;
        if (read_addr == 0) 
            continue;

        read_channel = dram_get_channel(read_addr);
        read_rank = dram_get_rank(read_addr);
        read_bank = dram_get_bank(read_addr);

        // bank is busy
        if (bank_request[read_channel][read_rank][read_bank].working) { // should we check this or not? how do we know if bank is busy or not for all requests in the queue?

            //DP ( if (warmup_complete[0]) {
            //cout << queue->NAME << " " << __func__ << " instr_id: " << queue->entry[i].instr_id << " bank is busy";
            //cout << " swrites: " << scheduled_writes[channel] << " sreads: " << scheduled_reads[channel];
            //cout << " write: " << +bank_request[read_channel][read_rank][read_bank].is_write << " read: " << +bank_request[read_channel][read_rank][read_bank].is_read << hex;
            //cout << " address: " << queue->entry[i].address << dec << " channel: " << read_channel << " rank: " << read_rank << " bank: " << read_bank << endl; });

            continue;
        }

        read_row = dram_get_row(read_addr);
        //read_column = dram_get_column(read_addr);

        // check open row
        if (bank_request[read_channel][read_rank][read_bank].open_row != read_row) {

            /*
            DP ( if (warmup_complete[0]) {
            cout << queue->NAME << " " << __func__ << " instr_id: " << queue->entry[i].instr_id << " row is inactive";
            cout << " swrites: " << scheduled_writes[channel] << " sreads: " << scheduled_reads[channel];
            cout << " write: " << +bank_request[read_channel][read_rank][read_bank].is_write << " read: " << +bank_request[read_channel][read_rank][read_bank].is_read << hex;
            cout << " address: " << queue->entry[i].address << dec << " channel: " << read_channel << " rank: " << read_rank << " bank: " << read_bank << endl; });
            */

            continue;
        }

        // select the oldest entry
        if (queue->entry[i].event_cycle < oldest_cycle) {
            oldest_cycle = queue->entry[i].event_cycle;
            oldest_index = i;
            row_buffer_hit = 1;
        }	  
    }

    if (oldest_index == -1) { // no matching open_row (row buffer miss)

        oldest_cycle = UINT64_MAX;
        for (uint32_t i=0; i<queue->SIZE; i++) {

            // already scheduled
            if (queue->entry[i].scheduled)
                continue;

            // empty entry
            read_addr = queue->entry[i].address;
            if (read_addr == 0) 
                continue;

            // bank is busy
            read_channel = dram_get_channel(read_addr);
            read_rank = dram_get_rank(read_addr);
            read_bank = dram_get_bank(read_addr);
            if (bank_request[read_channel][read_rank][read_bank].working) 
                continue;

            //read_row = dram_get_row(read_addr);
            //read_column = dram_get_column(read_addr);

            // select the oldest entry
            if (queue->entry[i].event_cycle < oldest_cycle) {
                oldest_cycle = queue->entry[i].event_cycle;
                oldest_index = i;
            }
        }
    }

    // at this point, the scheduler knows which bank to access and if the request is a row buffer hit or miss
    if (oldest_index != -1) { // scheduler might not find anything if all requests are already scheduled or all banks are busy

        uint64_t LATENCY = 0;
        if (row_buffer_hit)  
            LATENCY = tCAS;
        else 
            LATENCY = tRP + tRCD + tCAS;

        uint64_t op_addr = queue->entry[oldest_index].address;
        uint32_t op_cpu = queue->entry[oldest_index].cpu,
                 op_channel = dram_get_channel(op_addr), 
                 op_rank = dram_get_rank(op_addr), 
                 op_bank = dram_get_bank(op_addr), 
                 op_row = dram_get_row(op_addr);
#ifdef DEBUG_PRINT
        uint32_t op_column = dram_get_column(op_addr);
#endif

        // this bank is now busy
        bank_request[op_channel][op_rank][op_bank].working = 1;
        bank_request[op_channel][op_rank][op_bank].working_type = queue->entry[oldest_index].type;
        bank_request[op_channel][op_rank][op_bank].cycle_available = current_core_cycle[op_cpu] + LATENCY;

        bank_request[op_channel][op_rank][op_bank].request_index = oldest_index;
        bank_request[op_channel][op_rank][op_bank].row_buffer_hit = row_buffer_hit;
        if (queue->is_WQ) {
            bank_request[op_channel][op_rank][op_bank].is_write = 1;
            bank_request[op_channel][op_rank][op_bank].is_read = 0;
            scheduled_writes[op_channel]++;
#ifdef DRAM_ROW_MISS_PROOF
            bank_request[op_channel][op_rank][op_bank].open_source = 2;
#endif
        }
        else {
            bank_request[op_channel][op_rank][op_bank].is_write = 0;
            bank_request[op_channel][op_rank][op_bank].is_read = 1;
            scheduled_reads[op_channel]++;
#ifdef DRAM_ROW_MISS_PROOF
            BANK_REQUEST &br = bank_request[op_channel][op_rank][op_bank];
            br.scheduled_miss_cause = 0;
            br.scheduled_would_hit_last_read = 0;
            br.scheduled_would_hit_pre_reset = 0;
            br.scheduled_is_read_reopen = 0;
            br.scheduled_reopen_gap = 0;

            if (row_buffer_hit == 0) {
                if (br.open_source == 0) {
                    br.scheduled_miss_cause = 0; // Cold
                } else if (br.open_source == 3) {
                    br.scheduled_miss_cause = 1; // Mode-switch reset closed row
                    br.scheduled_would_hit_pre_reset = (op_row == br.pre_reset_row) ? 1 : 0;
                    br.scheduled_would_hit_last_read = (op_row == br.last_read_row) ? 1 : 0;
                } else if (br.open_source == 2) {
                    br.scheduled_miss_cause = 2; // Write (WQ) clobbered row
                    br.scheduled_would_hit_last_read = (op_row == br.last_read_row) ? 1 : 0;
                } else {
                    br.scheduled_miss_cause = 3; // Read-vs-Read conflict
                }

                auto it_seen = row_last_read_cycle[op_channel][op_rank][op_bank].find(op_row);
                if (it_seen != row_last_read_cycle[op_channel][op_rank][op_bank].end()) {
                    br.scheduled_is_read_reopen = 1;
                    br.scheduled_reopen_gap = (current_core_cycle[op_cpu] >= it_seen->second)
                        ? (current_core_cycle[op_cpu] - it_seen->second)
                        : 0;
                }

                // Count how many other unscheduled RQ entries currently match op_row in the same bank
                uint64_t same_row_buddies = 0;
                for (uint32_t qidx = 0; qidx < queue->SIZE; qidx++) {
                    if ((int)qidx == oldest_index || queue->entry[qidx].scheduled)
                        continue;
                    uint64_t qaddr = queue->entry[qidx].address;
                    if (qaddr == 0)
                        continue;
                    if (dram_get_rank(qaddr) == op_rank &&
                        dram_get_bank(qaddr) == op_bank &&
                        dram_get_row(qaddr) == op_row) {
                        same_row_buddies++;
                    }
                }
                rq_same_row_in_queue_at_miss_sum[op_channel] += same_row_buddies;
                rq_miss_schedule_samples[op_channel]++;
            }
            br.open_source = 1;
#endif
        }

        // update open row
        bank_request[op_channel][op_rank][op_bank].open_row = op_row;

        queue->entry[oldest_index].scheduled = 1;
        queue->entry[oldest_index].event_cycle = current_core_cycle[op_cpu] + LATENCY;

        update_schedule_cycle(queue);
        update_process_cycle(queue);

        DP (if (warmup_complete[op_cpu]) {
        cout << "[" << queue->NAME << "] " <<  __func__ << " instr_id: " << queue->entry[oldest_index].instr_id;
        cout << " row buffer: " << (row_buffer_hit ? (int)bank_request[op_channel][op_rank][op_bank].open_row : -1) << hex;
        cout << " address: " << queue->entry[oldest_index].address << " full_addr: " << queue->entry[oldest_index].full_addr << dec;
        cout << " index: " << oldest_index << " occupancy: " << queue->occupancy;
        cout << " ch: " << op_channel << " rank: " << op_rank << " bank: " << op_bank; // wrong from here
        cout << " row: " << op_row << " col: " << op_column;
        cout << " current: " << current_core_cycle[op_cpu] << " event: " << queue->entry[oldest_index].event_cycle << endl; });
    }
}

void MEMORY_CONTROLLER::process(PACKET_QUEUE *queue)
{
    uint32_t request_index = queue->next_process_index;

    // sanity check
    if (request_index == queue->SIZE)
        assert(0);

    uint8_t  op_type = queue->entry[request_index].type;
    uint64_t op_addr = queue->entry[request_index].address;
    uint32_t op_cpu = queue->entry[request_index].cpu,
             op_channel = dram_get_channel(op_addr), 
             op_rank = dram_get_rank(op_addr), 
             op_bank = dram_get_bank(op_addr);
#if defined(DEBUG_PRINT) || defined(DRAM_ROW_MISS_PROOF)
    uint32_t op_row = dram_get_row(op_addr);
#endif
#ifdef DEBUG_PRINT
    uint32_t op_column = dram_get_column(op_addr);
#endif

    // sanity check
    if (bank_request[op_channel][op_rank][op_bank].request_index != (int)request_index) {
        assert(0);
    }

    // paid all DRAM access latency, data is ready to be processed
    if (bank_request[op_channel][op_rank][op_bank].cycle_available <= current_core_cycle[op_cpu]) {

        // check if data bus is available
        if (dbus_cycle_available[op_channel] <= current_core_cycle[op_cpu]) {

            if (queue->is_WQ) {
                // update data bus cycle time
                dbus_cycle_available[op_channel] = current_core_cycle[op_cpu] + DRAM_DBUS_RETURN_TIME;

                if (bank_request[op_channel][op_rank][op_bank].row_buffer_hit)
                    queue->ROW_BUFFER_HIT++;
                else
                    queue->ROW_BUFFER_MISS++;

                // this bank is ready for another DRAM request
                bank_request[op_channel][op_rank][op_bank].request_index = -1;
                bank_request[op_channel][op_rank][op_bank].row_buffer_hit = 0;
                bank_request[op_channel][op_rank][op_bank].working = false;
                bank_request[op_channel][op_rank][op_bank].is_write = 0;
                bank_request[op_channel][op_rank][op_bank].is_read = 0;

                scheduled_writes[op_channel]--;
            } else {
                // update data bus cycle time
                dbus_cycle_available[op_channel] = current_core_cycle[op_cpu] + DRAM_DBUS_RETURN_TIME;
                queue->entry[request_index].event_cycle = dbus_cycle_available[op_channel]; 
                queue->entry[request_index].data_fill_level = FILL_DRAM; 

                DP ( if (warmup_complete[op_cpu]) {
                cout << "[" << queue->NAME << "] " <<  __func__ << " return data" << hex;
                cout << " address: " << queue->entry[request_index].address << " full_addr: " << queue->entry[request_index].full_addr << dec;
                cout << " occupancy: " << queue->occupancy << " channel: " << op_channel << " rank: " << op_rank << " bank: " << op_bank;
                cout << " row: " << op_row << " column: " << op_column;
                cout << " current_cycle: " << current_core_cycle[op_cpu] << " event_cycle: " << queue->entry[request_index].event_cycle << endl; });

                // send data back to the core cache hierarchy
                upper_level_dcache[op_cpu]->return_data(&queue->entry[request_index]);

                if (bank_request[op_channel][op_rank][op_bank].row_buffer_hit)
                    queue->ROW_BUFFER_HIT++;
                else
                    queue->ROW_BUFFER_MISS++;

#ifdef DRAM_ROW_MISS_PROOF
                {
                    BANK_REQUEST &br = bank_request[op_channel][op_rank][op_bank];
                    if (br.row_buffer_hit) {
                        rq_current_run_hits[op_channel][op_rank][op_bank]++;
                    } else {
                        if (rq_has_active_run[op_channel][op_rank][op_bank]) {
                            uint64_t rh = rq_current_run_hits[op_channel][op_rank][op_bank];
                            if (rh == 0)       rq_run_bins[op_channel][0]++;
                            else if (rh <= 3)  rq_run_bins[op_channel][1]++;
                            else if (rh <= 15) rq_run_bins[op_channel][2]++;
                            else               rq_run_bins[op_channel][3]++;
                            rq_run_total_activations[op_channel]++;
                        }
                        rq_has_active_run[op_channel][op_rank][op_bank] = 1;
                        rq_current_run_hits[op_channel][op_rank][op_bank] = 0;

                        if (br.scheduled_miss_cause == 0) {
                            rq_miss_cold[op_channel]++;
                        } else if (br.scheduled_miss_cause == 1) {
                            rq_miss_mode_switch[op_channel]++;
                            if (br.scheduled_would_hit_last_read)
                                rq_miss_mode_switch_would_hit_last_read[op_channel]++;
                            if (br.scheduled_would_hit_pre_reset)
                                rq_miss_mode_switch_would_hit_pre_reset[op_channel]++;
                        } else if (br.scheduled_miss_cause == 2) {
                            rq_miss_write_clobber[op_channel]++;
                            if (br.scheduled_would_hit_last_read)
                                rq_miss_write_clobber_broke_read_hit[op_channel]++;
                        } else {
                            rq_miss_read_conflict[op_channel]++;
                            if (br.scheduled_is_read_reopen)
                                rq_miss_read_conflict_reopen[op_channel]++;
                        }

                        if (br.scheduled_is_read_reopen) {
                            rq_miss_any_reopen[op_channel]++;
                            rq_reopen_gap_sum[op_channel] += br.scheduled_reopen_gap;
                            rq_reopen_gap_count[op_channel]++;
                        }
                    }

                    br.last_read_row = op_row;
                    read_rows_seen[op_channel][op_rank][op_bank].insert(op_row);
                    row_last_read_cycle[op_channel][op_rank][op_bank][op_row] = current_core_cycle[op_cpu];
                }
#endif

                // this bank is ready for another DRAM request
                bank_request[op_channel][op_rank][op_bank].request_index = -1;
                bank_request[op_channel][op_rank][op_bank].row_buffer_hit = 0;
                bank_request[op_channel][op_rank][op_bank].working = false;
                bank_request[op_channel][op_rank][op_bank].is_write = 0;
                bank_request[op_channel][op_rank][op_bank].is_read = 0;

                scheduled_reads[op_channel]--;
            }

            // remove the oldest entry
            queue->remove_queue(&queue->entry[request_index]);
            update_process_cycle(queue);
        }
        else { // data bus is busy, the available bank cycle time is fast-forwarded for faster simulation

#if 0
            // TODO: what if we can service prefetching request without dbus congestion?
            // can we have more timely prefetches and improve performance?
            if ((op_type == PREFETCH) || (op_type == LOAD)) {
                // just magically return prefetch request (no need to update data bus cycle time)
                /*
                dbus_cycle_available[op_channel] = current_core_cycle[op_cpu] + DRAM_DBUS_RETURN_TIME;
                queue->entry[request_index].event_cycle = dbus_cycle_available[op_channel]; 

                DP ( if (warmup_complete[op_cpu]) {
                cout << "[" << queue->NAME << "] " <<  __func__ << " return data" << hex;
                cout << " address: " << queue->entry[request_index].address << " full_addr: " << queue->entry[request_index].full_addr << dec;
                cout << " occupancy: " << queue->occupancy << " channel: " << op_channel << " rank: " << op_rank << " bank: " << op_bank;
                cout << " row: " << op_row << " column: " << op_column;
                cout << " current_cycle: " << current_core_cycle[op_cpu] << " event_cycle: " << queue->entry[request_index].event_cycle << endl; });
                */

                // send data back to the core cache hierarchy
                upper_level_dcache[op_cpu]->return_data(&queue->entry[request_index]);

                if (bank_request[op_channel][op_rank][op_bank].row_buffer_hit)
                    queue->ROW_BUFFER_HIT++;
                else
                    queue->ROW_BUFFER_MISS++;

                // this bank is ready for another DRAM request
                bank_request[op_channel][op_rank][op_bank].request_index = -1;
                bank_request[op_channel][op_rank][op_bank].row_buffer_hit = 0;
                bank_request[op_channel][op_rank][op_bank].working = false;
                bank_request[op_channel][op_rank][op_bank].is_write = 0;
                bank_request[op_channel][op_rank][op_bank].is_read = 0;

                scheduled_reads[op_channel]--;

                // remove the oldest entry
                queue->remove_queue(&queue->entry[request_index]);
                update_process_cycle(queue);

                return;
            }
#endif

            dbus_cycle_congested[op_channel] += (dbus_cycle_available[op_channel] - current_core_cycle[op_cpu]);
            bank_request[op_channel][op_rank][op_bank].cycle_available = dbus_cycle_available[op_channel];
            dbus_congested[NUM_TYPES][NUM_TYPES]++;
            dbus_congested[NUM_TYPES][op_type]++;
            dbus_congested[bank_request[op_channel][op_rank][op_bank].working_type][NUM_TYPES]++;
            dbus_congested[bank_request[op_channel][op_rank][op_bank].working_type][op_type]++;

            DP ( if (warmup_complete[op_cpu]) {
            cout << "[" << queue->NAME << "] " <<  __func__ << " dbus_occupied" << hex;
            cout << " address: " << queue->entry[request_index].address << " full_addr: " << queue->entry[request_index].full_addr << dec;
            cout << " occupancy: " << queue->occupancy << " channel: " << op_channel << " rank: " << op_rank << " bank: " << op_bank;
            cout << " row: " << op_row << " column: " << op_column;
            cout << " current_cycle: " << current_core_cycle[op_cpu] << " event_cycle: " << bank_request[op_channel][op_rank][op_bank].cycle_available << endl; });
        }
    }
}

int MEMORY_CONTROLLER::add_rq(PACKET *packet)
{
    // simply return read requests with dummy response before the warmup
    if (all_warmup_complete < NUM_CPUS) {
        if (packet->instruction) 
            upper_level_icache[packet->cpu]->return_data(packet);
        else // data
            upper_level_dcache[packet->cpu]->return_data(packet);

        return -1;
    }

    // check for the latest wirtebacks in the write queue
    uint32_t channel = dram_get_channel(packet->address);
    int wq_index = check_dram_queue(&WQ[channel], packet);
    if (wq_index != -1) {
        
        // no need to check fill level
        //if (packet->fill_level < fill_level) {

            packet->data = WQ[channel].entry[wq_index].data;
            if (packet->instruction) 
                upper_level_icache[packet->cpu]->return_data(packet);
            else // data
                upper_level_dcache[packet->cpu]->return_data(packet);
        //}

        DP ( if (packet->cpu) {
        cout << "[" << NAME << "_RQ] " << __func__ << " instr_id: " << packet->instr_id << " found recent writebacks";
        cout << hex << " read: " << packet->address << " writeback: " << WQ[channel].entry[wq_index].address << dec << endl; });

        ACCESS[1]++;
        HIT[1]++;

        WQ[channel].FORWARD++;
        RQ[channel].ACCESS++;
        //assert(0);

        return -1;
    }

    // check for duplicates in the read queue
    int index = check_dram_queue(&RQ[channel], packet);
    if (index != -1)
        return index; // merged index

    // search for the empty index
    for (index=0; index<DRAM_RQ_SIZE; index++) {
        if (RQ[channel].entry[index].address == 0) {
            
            RQ[channel].entry[index] = *packet;
            RQ[channel].occupancy++;
            rq_occupancy_sum[channel] += RQ[channel].occupancy;
            rq_occupancy_samples[channel]++;
            queue_occupancy_samples[channel]++;

#ifdef DEBUG_PRINT
            uint32_t channel = dram_get_channel(packet->address),
                     rank = dram_get_rank(packet->address),
                     bank = dram_get_bank(packet->address),
                     row = dram_get_row(packet->address),
                     column = dram_get_column(packet->address); 
#endif

#ifdef PRINT_QUEUE_TRACE
           if(packet->instr_id == QTRACE_INSTR_ID)
            {
            uint32_t channel = dram_get_channel(packet->address),
                     rank = dram_get_rank(packet->address),
                     bank = dram_get_bank(packet->address),
                     row = dram_get_row(packet->address),
                     column = dram_get_column(packet->address);
            cout << "[" << NAME << "_RQ] " <<  __func__ << " instr_id: " << packet->instr_id << " address: " << hex << packet->address;
            cout << " full_addr: " << packet->full_addr << dec << " ch: " << channel;
            cout << " rank: " << rank << " bank: " << bank << " row: " << row << " col: " << column;
            cout << " occupancy: " << RQ[channel].occupancy << " current: " << current_core_cycle[packet->cpu] << " event: " << packet->event_cycle << " cpu: "<<packet->cpu<<endl;
    }
#endif


            DP ( if(warmup_complete[packet->cpu]) {
            cout << "[" << NAME << "_RQ] " <<  __func__ << " instr_id: " << packet->instr_id << " address: " << hex << packet->address;
            cout << " full_addr: " << packet->full_addr << dec << " ch: " << channel;
            cout << " rank: " << rank << " bank: " << bank << " row: " << row << " col: " << column;
            cout << " occupancy: " << RQ[channel].occupancy << " current: " << current_core_cycle[packet->cpu] << " event: " << packet->event_cycle << endl; });

            break;
        }
    }

    update_schedule_cycle(&RQ[channel]);

    return -1;
}

int MEMORY_CONTROLLER::add_wq(PACKET *packet)
{
    // simply drop write requests before the warmup
    if (all_warmup_complete < NUM_CPUS)
        return -1;

    // check for duplicates in the write queue
    uint32_t channel = dram_get_channel(packet->address);
    int index = check_dram_queue(&WQ[channel], packet);
    if (index != -1)
        return index; // merged index

    // search for the empty index
    for (index=0; index<DRAM_WQ_SIZE; index++) {
        if (WQ[channel].entry[index].address == 0) {
            
            WQ[channel].entry[index] = *packet;
            WQ[channel].occupancy++;
            wq_occupancy_sum[channel] += WQ[channel].occupancy;
            wq_occupancy_samples[channel]++;
            queue_occupancy_samples[channel]++;
#ifdef DEBUG_PRINT
            uint32_t channel = dram_get_channel(packet->address),
                     rank = dram_get_rank(packet->address),
                     bank = dram_get_bank(packet->address),
                     row = dram_get_row(packet->address),
                     column = dram_get_column(packet->address); 
#endif


#ifdef PRINT_QUEUE_TRACE
            if(packet->instr_id == QTRACE_INSTR_ID)
            {
            uint32_t channel = dram_get_channel(packet->address),
                     rank = dram_get_rank(packet->address),
                     bank = dram_get_bank(packet->address),
                     row = dram_get_row(packet->address),
                     column = dram_get_column(packet->address);
                  cout << "[" << NAME << "_WQ] " <<  __func__ << " instr_id: " << packet->instr_id << " address: " << hex << packet->address;
            cout << " full_addr: " << packet->full_addr << dec << " ch: " << channel;
            cout << " rank: " << rank << " bank: " << bank << " row: " << row << " col: " << column;
            cout << " occupancy: " << WQ[channel].occupancy << " current: " << current_core_cycle[packet->cpu] << " event: " << packet->event_cycle << " cpu: "<<packet->cpu<<endl;
    }
#endif


            DP ( if(warmup_complete[packet->cpu]) {
            cout << "[" << NAME << "_WQ] " <<  __func__ << " instr_id: " << packet->instr_id << " address: " << hex << packet->address;
            cout << " full_addr: " << packet->full_addr << dec << " ch: " << channel;
            cout << " rank: " << rank << " bank: " << bank << " row: " << row << " col: " << column;
            cout << " occupancy: " << WQ[channel].occupancy << " current: " << current_core_cycle[packet->cpu] << " event: " << packet->event_cycle << endl; });

            break;
        }
    }

    update_schedule_cycle(&WQ[channel]);

    return -1;
}

int MEMORY_CONTROLLER::add_pq(PACKET *packet)
{
    return add_rq(packet);
}

void MEMORY_CONTROLLER::return_data(PACKET *packet)
{

}

void MEMORY_CONTROLLER::update_schedule_cycle(PACKET_QUEUE *queue)
{
    // update next_schedule_cycle
    uint64_t min_cycle = UINT64_MAX;
    uint32_t min_index = queue->SIZE;
    for (uint32_t i=0; i<queue->SIZE; i++) {
        /*
        DP (if (warmup_complete[queue->entry[min_index].cpu]) {
        cout << "[" << queue->NAME << "] " <<  __func__ << " instr_id: " << queue->entry[i].instr_id;
        cout << " index: " << i << " address: " << hex << queue->entry[i].address << dec << " scheduled: " << +queue->entry[i].scheduled;
        cout << " event: " << queue->entry[i].event_cycle << " min_cycle: " << min_cycle << endl;
        });
        */

        if (queue->entry[i].address && (queue->entry[i].scheduled == 0) && (queue->entry[i].event_cycle < min_cycle)) {
            min_cycle = queue->entry[i].event_cycle;
            min_index = i;
        }
    }
    
    queue->next_schedule_cycle = min_cycle;
    queue->next_schedule_index = min_index;
    if (min_index < queue->SIZE) {

        DP (if (warmup_complete[queue->entry[min_index].cpu]) {
        cout << "[" << queue->NAME << "] " <<  __func__ << " instr_id: " << queue->entry[min_index].instr_id;
        cout << " address: " << hex << queue->entry[min_index].address << " full_addr: " << queue->entry[min_index].full_addr;
        cout << " data: " << queue->entry[min_index].data << dec;
        cout << " event: " << queue->entry[min_index].event_cycle << " current: " << current_core_cycle[queue->entry[min_index].cpu] << " next: " << queue->next_schedule_cycle << endl; });
    }
}

void MEMORY_CONTROLLER::update_process_cycle(PACKET_QUEUE *queue)
{
    // update next_process_cycle
    uint64_t min_cycle = UINT64_MAX;
    uint32_t min_index = queue->SIZE;
    for (uint32_t i=0; i<queue->SIZE; i++) {
        if (queue->entry[i].scheduled && (queue->entry[i].event_cycle < min_cycle)) {
            min_cycle = queue->entry[i].event_cycle;
            min_index = i;
        }
    }
    
    queue->next_process_cycle = min_cycle;
    queue->next_process_index = min_index;
    if (min_index < queue->SIZE) {

        DP (if (warmup_complete[queue->entry[min_index].cpu]) {
        cout << "[" << queue->NAME << "] " <<  __func__ << " instr_id: " << queue->entry[min_index].instr_id;
        cout << " address: " << hex << queue->entry[min_index].address << " full_addr: " << queue->entry[min_index].full_addr;
        cout << " data: " << queue->entry[min_index].data << dec << " num_returned: " << queue->num_returned;
        cout << " event: " << queue->entry[min_index].event_cycle << " current: " << current_core_cycle[queue->entry[min_index].cpu] << " next: " << queue->next_process_cycle << endl; });
    }
}

int MEMORY_CONTROLLER::check_dram_queue(PACKET_QUEUE *queue, PACKET *packet)
{
    // search write queue
    for (uint32_t index=0; index<queue->SIZE; index++) {
        if (queue->entry[index].address == packet->address) {
            
            DP ( if (warmup_complete[packet->cpu]) {
            cout << "[" << queue->NAME << "] " << __func__ << " same entry instr_id: " << packet->instr_id << " prior_id: " << queue->entry[index].instr_id;
            cout << " address: " << hex << packet->address << " full_addr: " << packet->full_addr << dec << endl; });

            return index;
        }
    }

    DP ( if (warmup_complete[packet->cpu]) {
    cout << "[" << queue->NAME << "] " << __func__ << " new address: " << hex << packet->address;
    cout << " full_addr: " << packet->full_addr << dec << endl; });

    DP ( if (warmup_complete[packet->cpu] && (queue->occupancy == queue->SIZE)) {
    cout << "[" << queue->NAME << "] " << __func__ << " mshr is full";
    cout << " instr_id: " << packet->instr_id << " mshr occupancy: " << queue->occupancy;
    cout << " address: " << hex << packet->address;
    cout << " full_addr: " << packet->full_addr << dec;
    cout << " cycle: " << current_core_cycle[packet->cpu] << endl; });

    return -1;
}

uint32_t MEMORY_CONTROLLER::dram_get_channel(uint64_t address)
{
    if (LOG2_DRAM_CHANNELS == 0)
        return 0;

    int shift = 0;

    return (uint32_t) (address >> shift) & (DRAM_CHANNELS - 1);
}

uint32_t MEMORY_CONTROLLER::dram_get_bank(uint64_t address)
{
    if (LOG2_DRAM_BANKS == 0)
        return 0;

    int shift = LOG2_DRAM_CHANNELS;

    return (uint32_t) (address >> shift) & (DRAM_BANKS - 1);
}

uint32_t MEMORY_CONTROLLER::dram_get_column(uint64_t address)
{
    if (LOG2_DRAM_COLUMNS == 0)
        return 0;

    int shift = LOG2_DRAM_BANKS + LOG2_DRAM_CHANNELS;

    return (uint32_t) (address >> shift) & (DRAM_COLUMNS - 1);
}

uint32_t MEMORY_CONTROLLER::dram_get_rank(uint64_t address)
{
    if (LOG2_DRAM_RANKS == 0)
        return 0;

    int shift = LOG2_DRAM_COLUMNS + LOG2_DRAM_BANKS + LOG2_DRAM_CHANNELS;

    return (uint32_t) (address >> shift) & (DRAM_RANKS - 1);
}

uint32_t MEMORY_CONTROLLER::dram_get_row(uint64_t address)
{
    if (LOG2_DRAM_ROWS == 0)
        return 0;

    int shift = LOG2_DRAM_RANKS + LOG2_DRAM_COLUMNS + LOG2_DRAM_BANKS + LOG2_DRAM_CHANNELS;

    return (uint32_t) (address >> shift) & (DRAM_ROWS - 1);
}

uint32_t MEMORY_CONTROLLER::get_occupancy(uint8_t queue_type, uint64_t address)
{
    uint32_t channel = dram_get_channel(address);
    if (queue_type == 1)
        return RQ[channel].occupancy;
    else if (queue_type == 2)
        return WQ[channel].occupancy;

    return 0;
}

uint32_t MEMORY_CONTROLLER::get_size(uint8_t queue_type, uint64_t address)
{
    uint32_t channel = dram_get_channel(address);
    if (queue_type == 1)
        return RQ[channel].SIZE;
    else if (queue_type == 2)
        return WQ[channel].SIZE;

    return 0;
}

void MEMORY_CONTROLLER::increment_WQ_FULL(uint64_t address)
{
    uint32_t channel = dram_get_channel(address);
    WQ[channel].FULL++;
}

void MEMORY_CONTROLLER::print_DRAM_busy_stats()
{
	cout << " All warmup complete: " << unsigned(all_warmup_complete) << endl;
	for(uint32_t i = 0; i < DRAM_CHANNELS; i++)
	{
		cout << "Channel " << i << " Bank busy for read cycles: " << sum_cycles_read[i] << endl;
		cout << "Channel " << i << " Bank busy for write cycles: " << sum_cycles_write[i] << endl;
	}

	for(uint32_t i = 0; i < DRAM_CHANNELS; i++)
	{
		cout << "Channel " << i << endl;
		for(uint32_t j = 0; j < DRAM_RANKS; j++)
		{
			cout << "Rank " << j << endl;
			for(uint32_t k = 0; k <= DRAM_BANKS; k++)
			{
				cout << k << "banks busy for read cycles: " << banks_busy_read_cycles[i][j][k] << endl;
				cout << k << "banks busy for write cycles: " << banks_busy_write_cycles[i][j][k] << endl;
			}
		}
	}
}

#ifdef DRAM_ROW_MISS_PROOF
void MEMORY_CONTROLLER::reset_dram_proof_stats()
{
    for (uint32_t c = 0; c < DRAM_CHANNELS; c++) {
        rq_miss_cold[c] = 0;
        rq_miss_mode_switch[c] = 0;
        rq_miss_write_clobber[c] = 0;
        rq_miss_read_conflict[c] = 0;

        rq_miss_mode_switch_would_hit_last_read[c] = 0;
        rq_miss_mode_switch_would_hit_pre_reset[c] = 0;
        rq_miss_write_clobber_broke_read_hit[c] = 0;
        rq_miss_read_conflict_reopen[c] = 0;
        rq_miss_any_reopen[c] = 0;
        rq_reopen_gap_sum[c] = 0;
        rq_reopen_gap_count[c] = 0;
        rq_same_row_in_queue_at_miss_sum[c] = 0;
        rq_miss_schedule_samples[c] = 0;

        for (int b = 0; b < 4; b++)
            rq_run_bins[c][b] = 0;
        rq_run_total_activations[c] = 0;

        for (uint32_t r = 0; r < DRAM_RANKS; r++) {
            for (uint32_t bk = 0; bk < DRAM_BANKS; bk++) {
                rq_current_run_hits[c][r][bk] = 0;
                rq_has_active_run[c][r][bk] = 0;
                read_rows_seen[c][r][bk].clear();
                row_last_read_cycle[c][r][bk].clear();

                bank_request[c][r][bk].open_source = 0;
                bank_request[c][r][bk].scheduled_miss_cause = 0;
                bank_request[c][r][bk].scheduled_would_hit_last_read = 0;
                bank_request[c][r][bk].scheduled_would_hit_pre_reset = 0;
                bank_request[c][r][bk].scheduled_is_read_reopen = 0;
                bank_request[c][r][bk].scheduled_reopen_gap = 0;
                bank_request[c][r][bk].last_read_row = UINT32_MAX;
                bank_request[c][r][bk].pre_reset_row = UINT32_MAX;
            }
        }
    }
}

void MEMORY_CONTROLLER::print_dram_proof_stats()
{
    cout << endl << "=== DRAM RQ ROW_BUFFER_MISS ATTRIBUTION PROOF ===" << endl;
    for (uint32_t c = 0; c < DRAM_CHANNELS; c++) {
        uint64_t total_miss = RQ[c].ROW_BUFFER_MISS;
        uint64_t total_hit  = RQ[c].ROW_BUFFER_HIT;
        uint64_t sum_causes = rq_miss_cold[c] + rq_miss_mode_switch[c] + rq_miss_write_clobber[c] + rq_miss_read_conflict[c];

        uint64_t unique_rows = 0;
        uint64_t bins[4] = {rq_run_bins[c][0], rq_run_bins[c][1], rq_run_bins[c][2], rq_run_bins[c][3]};
        uint64_t total_acts = rq_run_total_activations[c];
        for (uint32_t r = 0; r < DRAM_RANKS; r++) {
            for (uint32_t bk = 0; bk < DRAM_BANKS; bk++) {
                unique_rows += read_rows_seen[c][r][bk].size();
                if (rq_has_active_run[c][r][bk]) {
                    uint64_t rh = rq_current_run_hits[c][r][bk];
                    if (rh == 0)       bins[0]++;
                    else if (rh <= 3)  bins[1]++;
                    else if (rh <= 15) bins[2]++;
                    else               bins[3]++;
                    total_acts++;
                }
            }
        }

        auto pct = [](uint64_t num, uint64_t den) -> double {
            return den ? (100.0 * static_cast<double>(num) / static_cast<double>(den)) : 0.0;
        };

        cout << "CHANNEL " << c << " RQ_ROW_MISS: " << total_miss
             << " (Attributed Sum: " << sum_causes << ", RQ_ROW_HIT: " << total_hit << ")" << endl;
        cout << "  1. Cold Bank Misses:          " << rq_miss_cold[c]
             << " (" << pct(rq_miss_cold[c], total_miss) << "%)" << endl;
        cout << "  2. Mode-Switch Closed Misses: " << rq_miss_mode_switch[c]
             << " (" << pct(rq_miss_mode_switch[c], total_miss) << "%)"
             << " | would_hit_pre_reset: " << rq_miss_mode_switch_would_hit_pre_reset[c]
             << ", would_hit_last_read: " << rq_miss_mode_switch_would_hit_last_read[c] << endl;
        cout << "  3. Write (WQ) Clobbered:      " << rq_miss_write_clobber[c]
             << " (" << pct(rq_miss_write_clobber[c], total_miss) << "%)"
             << " | directly_broke_same_read_row: " << rq_miss_write_clobber_broke_read_hit[c]
             << " (" << pct(rq_miss_write_clobber_broke_read_hit[c], total_miss) << "% of all misses)" << endl;
        cout << "  4. Read-vs-Read Conflicts:    " << rq_miss_read_conflict[c]
             << " (" << pct(rq_miss_read_conflict[c], total_miss) << "%)"
             << " | reopen_of_previously_read_row: " << rq_miss_read_conflict_reopen[c]
             << " (" << pct(rq_miss_read_conflict_reopen[c], rq_miss_read_conflict[c]) << "% of read conflicts)" << endl;

        cout << "  --- Stream-Thinning & Interleaving Metrics ---" << endl;
        cout << "  Unique Read Rows Touched:     " << unique_rows
             << " | Activations per Unique Row: "
             << (unique_rows ? (static_cast<double>(total_miss) / static_cast<double>(unique_rows)) : 0.0) << "x" << endl;
        cout << "  Total Re-open Misses (Any):   " << rq_miss_any_reopen[c]
             << " (" << pct(rq_miss_any_reopen[c], total_miss) << "%)"
             << " | Avg Gap Since Last Read on Row: "
             << (rq_reopen_gap_count[c] ? (static_cast<double>(rq_reopen_gap_sum[c]) / static_cast<double>(rq_reopen_gap_count[c])) : 0.0)
             << " cycles" << endl;
        cout << "  Avg Same-Row Buddies in RQ at Miss Schedule: "
             << (rq_miss_schedule_samples[c] ? (static_cast<double>(rq_same_row_in_queue_at_miss_sum[c]) / static_cast<double>(rq_miss_schedule_samples[c])) : 0.0)
             << " (samples: " << rq_miss_schedule_samples[c] << ")" << endl;
        cout << "  Avg RQ Hits per Row Activation: "
             << (total_acts ? (static_cast<double>(total_hit) / static_cast<double>(total_acts)) : 0.0) << endl;
        cout << "  Read Run-Length Distribution (hits per activation, total=" << total_acts << "):"
             << " 0_hits=" << bins[0] << " (" << pct(bins[0], total_acts) << "%),"
             << " 1-3=" << bins[1] << " (" << pct(bins[1], total_acts) << "%),"
             << " 4-15=" << bins[2] << " (" << pct(bins[2], total_acts) << "%),"
             << " 16+=" << bins[3] << " (" << pct(bins[3], total_acts) << "%)" << endl;
    }
    cout << "================================================" << endl;
}
#endif
