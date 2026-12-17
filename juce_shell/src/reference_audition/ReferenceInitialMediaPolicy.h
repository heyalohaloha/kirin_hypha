#pragma once

namespace hypha::reference_audition
{
// A host surface is required only for the three shipping Mac POST wrappers.
template <typename Wrapper>
inline constexpr bool deferInitialReferenceMedia (bool mac, bool post, Wrapper wrapper) noexcept
{
    return mac && post && (wrapper == Wrapper::wrapperType_AudioUnit
        || wrapper == Wrapper::wrapperType_VST3 || wrapper == Wrapper::wrapperType_AAX);
}

// On the deferred path only the B/REF worker needs the catalog's song-file facts.
inline constexpr bool probeReferenceSongFiles (bool mediaAllowed, bool deferred, bool songWorker) noexcept
{
    return mediaAllowed && (!deferred || songWorker);
}
}
