#pragma once
#include "ProductSignalTypes.h"
#include "ProductAutoExportProof.h"
#include <memory>

struct KirinSignalTrialOwner;
struct KirinMeasureDisplayOwner;

namespace hypha::signal_product
{
// POST-local, off the audio thread. No change to the PRE/POST bridge or
// NativeResult layout. An unread packet dies with its exact participant.
extern "C" void* kirin_hypha_auto_take_part (KirinSignalTrialOwner*) noexcept;
extern "C" void kirin_hypha_auto_free_part (void*) noexcept;
struct DeleteFilePart
{
    void operator() (void* p) const noexcept { kirin_hypha_auto_free_part (p); }
};
using FilePart = std::unique_ptr<void, DeleteFilePart>;
FilePart takeFilePart (Word serial) noexcept;

extern "C" void* kirin_hypha_signal_file_copy (const KirinSignalTrialOwner*) noexcept;
extern "C" void kirin_hypha_signal_file_free (void*) noexcept;
extern "C" std::uint8_t kirin_hypha_signal_file_accept (KirinMeasureDisplayOwner*, void*, Word, Word,
                                                       Word, Word, const char*) noexcept;
struct DeleteSignalFile
{
    void operator() (void* p) const noexcept { kirin_hypha_signal_file_free (p); }
};
using SignalFile = std::unique_ptr<void, DeleteSignalFile>;
SignalFile takeSignalFile (Word serial) noexcept;

struct FileBin
{
    double x {}, value[5] {};
    std::uint32_t mask {};
    const char* reason {};
};
struct FileSeries
{
    Word run, plan, trial;
    std::uint32_t ordinal, axis;
    const char *reference, *band, *unit;
    const FileBin* bins;
    std::size_t count;
    double row;
    std::uint32_t hasRow, aligned;
    std::uint32_t added; // 1: the sweep's added frequencies, saved after every curve
};
extern "C" void kirin_hypha_auto_begin (KirinMeasureDisplayOwner*, Word, const char*, std::size_t) noexcept;
extern "C" std::uint8_t kirin_hypha_auto_accept (KirinMeasureDisplayOwner*, void*, Word, std::uint32_t,
                                                Word, Word, Word, Word, std::uint32_t) noexcept;
extern "C" std::uint8_t kirin_hypha_auto_curves_begin (KirinMeasureDisplayOwner*, Word, std::uint8_t) noexcept;
extern "C" std::uint8_t kirin_hypha_auto_curve (KirinMeasureDisplayOwner*, const FileSeries*) noexcept;
extern "C" std::uint8_t kirin_hypha_auto_matches (KirinMeasureDisplayOwner*, Word, Word) noexcept;
extern "C" Word kirin_hypha_auto_seal (KirinMeasureDisplayOwner*, Word, std::uint8_t) noexcept;
using FileWriter = std::uint8_t (*) (void*, const std::uint8_t*, std::size_t, const std::uint8_t*, std::size_t);
extern "C" std::uint8_t kirin_hypha_measure_auto_write (KirinMeasureDisplayOwner*, Word, FileWriter, void*) noexcept;
extern "C" std::uint8_t kirin_hypha_measure_auto_copy_for_backup (KirinMeasureDisplayOwner*, Word, Word,
                                                               FileWriter, void*) noexcept;
}
