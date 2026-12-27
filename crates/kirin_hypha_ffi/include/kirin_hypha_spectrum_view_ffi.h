#pragma once

/* Same-candidate POST Spectrum view. Missing SHAPE bins have explicit validity, not zero delta. */
typedef struct {
  uint8_t status;
  uint8_t has_data;
  uint8_t channel_mode;
  uint8_t channels;
  uint32_t sample_rate;
  float min_hz;
  float max_hz;
  float pre_dbfs[KIRIN_SPECTRUM_BAND_COUNT];
  float post_dbfs[KIRIN_SPECTRUM_BAND_COUNT];
  float display_db[KIRIN_SPECTRUM_BAND_COUNT];
  int64_t presentation_end_samples;
  uint32_t aperture_samples;
  uint32_t fft_size;
  float approximate_below_hz;
  uint8_t post_has_data;
  uint8_t post_reserved[3];
  uint8_t shape_has_energy;
  uint8_t analysis_view;
  uint8_t shape_reserved[2];
  float shape_energy_delta_db;
  float shape_db[KIRIN_SPECTRUM_BAND_COUNT];
  uint8_t shape_valid[KIRIN_SPECTRUM_BAND_COUNT];
} KirinSpectrumView;

/* View-only trust for a band in a current paired snapshot. */
enum {
  KIRIN_SPECTRUM_BAND_MISSING = 0,
  KIRIN_SPECTRUM_BAND_DAMPED = 1,
  KIRIN_SPECTRUM_BAND_SUFFICIENT = 2
};
uint8_t kirin_hypha_spectrum_band_trust(float pre_dbfs, float post_dbfs,
                                        bool shape, bool shape_valid);

#define KIRIN_SPECTRUM_BATCH_CAPACITY 8

typedef struct {
  KirinSpectrumView latest;
  uint32_t count;
  uint32_t reserved;
  KirinSpectrumView frames[KIRIN_SPECTRUM_BATCH_CAPACITY];
} KirinSpectrumBatch;

/* UI-only: the batch and both identities are one coherent publication. Nonzero identities
   survive GUI polling stalls, but change at real gaps. False preserves every output. */
bool kirin_hypha_poll_spectrum_batch_continuous(KirinHypha* handle, KirinSpectrumBatch* out,
                                               uint64_t* post_continuity, uint64_t* delta_continuity);
/* UI thread only. Live proof or an explicit optional Watch withdrawal. */
bool kirin_hypha_poll_spectrum_batch_watch(KirinHypha* handle, KirinSpectrumBatch* out,
                                          uint64_t* post_continuity, uint64_t* delta_continuity,
                                          bool watch_current);

uint8_t kirin_hypha_poll_spectrum_batch_typed(KirinHypha* handle, uint32_t out_size, KirinSpectrumBatch* out, uint64_t* post_continuity, uint64_t* delta_continuity, uint8_t watch_mode);

#define KIRIN_WATCH_FOCUS_TRAIL_CAPACITY 48
typedef struct {
  uint32_t sample_rate, trail_count;
  float min_hz, max_hz, focus_hz;
  uint8_t shape, have_mark, reserved[2];
  int64_t mark_end;
  int64_t trail_end[KIRIN_WATCH_FOCUS_TRAIL_CAPACITY];
  float trail_db[KIRIN_WATCH_FOCUS_TRAIL_CAPACITY];
  float mark_db[KIRIN_SPECTRUM_BAND_COUNT];
  uint8_t mark_valid[KIRIN_SPECTRUM_BAND_COUNT];
} KirinWatchSpectrumMarksV1;

/* UI only. Null withdraws this editor's measurement snapshot. */
void kirin_hypha_watch_spectrum_marks(KirinHypha*, const KirinWatchSpectrumMarksV1*, size_t);

typedef struct {
  int64_t end_sample;
  uint64_t continuity;
  uint32_t sample_rate, count;
  float hz[3], db[3];
} KirinWatchSpectrumLowPeaksV1;
void kirin_hypha_watch_spectrum_low_peaks(KirinHypha*, const KirinWatchSpectrumLowPeaksV1*, size_t);
