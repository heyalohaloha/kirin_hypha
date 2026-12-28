/* TIME履歴を古い順で最大out_capacity件取得。競合時はfalse、out_countを変更しない。 */
bool kirin_hypha_poll_meter_history(KirinHypha* handle,
                                    uint8_t resolution,
                                    KirinMeterHistoryEntry* out,
                                    uint32_t out_capacity,
                                    uint32_t* out_count);

/* 指定時間範囲を維持しつつ、min/max/meanを画面列数以下へ集約して返す。 */
bool kirin_hypha_poll_meter_history_decimated(KirinHypha* handle,
                                              uint8_t resolution,
                                              uint32_t max_entries,
                                              KirinMeterHistoryEntry* out,
                                              uint32_t out_capacity,
                                              uint32_t* out_count);

/* POST−PRE TIME履歴。同一presentation sample終端で結合できた点だけを返す。 */
bool kirin_hypha_poll_meter_delta_history(KirinHypha* handle,
                                          uint8_t resolution,
                                          KirinMeterHistoryEntry* out,
                                          uint32_t out_capacity,
                                          uint32_t* out_count);
bool kirin_hypha_poll_meter_delta_history_decimated(KirinHypha* handle,
                                                    uint8_t resolution,
                                                    uint32_t max_entries,
                                                    KirinMeterHistoryEntry* out,
                                                    uint32_t out_capacity,
                                                    uint32_t* out_count);
