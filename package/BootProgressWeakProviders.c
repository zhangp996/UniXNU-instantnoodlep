/* Neutral weak fallbacks for optional UniXNU-sheng bring-up telemetry.
 * Target-local integration adapter for xnu10063/SM8250, not official sheng code.
 * No screen, framebuffer, console, storage, power, or security implementation.
 * These definitions only make the official BootProgress object link when its
 * optional providers are absent. Counters stay zero; callbacks are no-ops.
 * Availability of optional telemetry must NOT be inferred from zero values.
 * boot_reset_bootloader explicitly refuses with -95 (EOPNOTSUPP).
 */
typedef unsigned long long uint64_t;
typedef unsigned int uint32_t;
typedef int int32_t;
typedef long long int64_t;
#define W __attribute__((weak))
#define WU32(name) W volatile uint32_t name = 0
#define WU64(name) W volatile uint64_t name = 0
#define WFN(name) W __attribute__((noinline,used)) name
WU32(boot_process_attempts); WU32(boot_process_busy); WU32(boot_process_seen);
W char boot_process_rows[10][120] = {{0}};
W volatile unsigned boot_ui_trace_phase = 0, boot_ui_trace_index = 0;
W unsigned boot_ui_trace_ready = 0;
W char boot_ui_trace_rows[14][120] = {{0}};
W char boot_ui_trace_label[120] = {0};
WU64(native_adreno_audit_ticks); WU32(native_adreno_audit_attr);
W uint64_t native_adreno_cache_stats[5] = {0};
W uint32_t native_adreno_coherence[8] = {0};
WU64(native_adreno_reassert_ticks);
W uint32_t native_adreno_wc_audit[6] = {0}; WU32(native_adreno_wc_distrusted);
W char native_cpufreq_row[120] = {0}; WU32(native_cpufreq_stage);
WU64(native_data_persist_errors); WU64(native_data_persist_first_lba);
WU32(native_data_persist_gpt); WU32(native_data_persist_gpt_after); WU32(native_data_persist_header);
WU64(native_data_persist_loaded); WU64(native_data_persist_present); WU32(native_data_persist_state);
WU64(native_data_persist_syncs); WU64(native_data_persist_writes);
WU64(native_gop_gpu_abandoned); WU64(native_gop_gpu_completions); WU64(native_gop_gpu_failures); WU64(native_gop_gpu_offers);
W volatile uint32_t native_hid_input_events[8] = {0}; W volatile int32_t native_hid_input_results[8] = {0};
WU32(native_legacy_client_calls); W char native_legacy_client_class[64] = {0};
W volatile int32_t native_legacy_client_pid = 0, native_legacy_client_status = 0; WU32(native_legacy_client_type);
WU64(native_legacy_copy_bytes_last); WU64(native_legacy_copy_bytes_sum); WU64(native_legacy_copy_last); WU64(native_legacy_copy_max); WU64(native_legacy_copy_n); WU64(native_legacy_copy_sum);
WU64(native_legacy_early_failures); WU64(native_legacy_early_retires);
W uint64_t native_legacy_frame_color_counts[8][4] = {{0}};
W uint64_t native_legacy_frame_color_other[8] = {0};
W uint32_t native_legacy_frame_colors[8][4] = {{0}};
WU32(native_legacy_frame_count); W uint32_t native_legacy_frame_kind[32] = {0}; W uint32_t native_legacy_frame_time[32] = {0};
W uint64_t native_legacy_frame_stats[32][5] = {{0}};
WU64(native_legacy_gop_bytes); WU64(native_legacy_gop_physical); WU64(native_legacy_gop_virtual);
WU32(native_legacy_gpu_fallbacks); WU32(native_legacy_gpu_last_status);
WU32(native_legacy_guard_slot); WU32(native_legacy_pm_callbacks); WU32(native_legacy_pm_calls); WU32(native_legacy_pm_stage);
WU32(native_legacy_prepare_attempts); WU32(native_legacy_prepare_calls); WU32(native_legacy_prepare_reason);
W char native_legacy_rej_class[32] = {0}; WU32(native_legacy_rej_reason);
W uint32_t native_legacy_rej_size[2] = {0}; W uint32_t native_legacy_rej_state[3] = {0};
W uint64_t native_legacy_rej_surface[7] = {0}; W uint64_t native_legacy_rej_surfaces[4] = {0};
WU32(native_legacy_retirement_calls); WU32(native_legacy_stage);
WU32(native_legacy_swap_accepted_count); WU32(native_legacy_swap_rejected_count); WU32(native_legacy_swap_validation_calls); WU32(native_legacy_swap_validation_reason); WU32(native_legacy_swap_validation_result);
WU64(native_legacy_transfer_bytes); WU32(native_legacy_transfer_calls); W volatile int32_t native_legacy_transfer_status = 0;
WU64(native_ram_block_resident_bytes); WU32(native_ram_block_sparse);
WU32(native_touch_count); W char native_touch_rows[4][120] = {{0}}; W volatile unsigned native_touch_stage_req = 0;
WU32(native_ufs_matched); WU32(native_ufs_probe_calls); WU64(native_ufs_read_ticks); WU64(native_ufs_verify_ticks); WU32(native_ufs_root_step);
W const char * volatile native_ufs_root_failure = 0;
/* BootLatencyTrace tests these optional hook pointers; keep them NULL, not stubs. */
W uint64_t sheng_sb_wait_tid = 0;
W void (*sheng_sb_wait_hook)(unsigned,uint64_t,unsigned,int,uint32_t) = 0;
W void (*sheng_unnest_hook)(uint64_t,uint64_t) = 0;
W void (*sheng_user_exit_hook)(int,int,uint32_t,uint64_t,const char *,const char *) = 0;
W void (*sheng_user_fault_hook)(int,const int64_t *,unsigned) = 0;
/* Optional side channels only: absence is represented by doing nothing. */
WFN(void boot_log_startup_result(const char *stage, int result)) { (void)stage; (void)result; }
WFN(void boot_log_startup_stage(int pid, const char *stage)) { (void)pid; (void)stage; }
WFN(void boot_log_tick(unsigned now)) { (void)now; }
WFN(void boot_process_capture(void)) { }
WFN(void boot_process_snapshot(void)) { }
WFN(void boot_progress_persist(const char *line, uint32_t color)) { (void)line; (void)color; }
WFN(void boot_ui_trace_snapshot(unsigned seconds)) { (void)seconds; }
WFN(unsigned boot_ui_trace_role_rows(unsigned role, char rows[][120], unsigned max, unsigned detail)) { (void)role; (void)rows; (void)max; (void)detail; return 0; }
WFN(void sheng_cpufreq_poll(void)) { }
WFN(void sheng_wait_display_ready(uint32_t timeout_ms)) { (void)timeout_ms; }
/* Refuse a reset request rather than fabricating a BootReset implementation. */
WFN(int boot_reset_bootloader(char *text, unsigned cap)) { (void)text; (void)cap; return -95; }
