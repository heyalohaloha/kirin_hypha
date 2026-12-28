#pragma once
#include "HyphaSpaceLiveTap.h"
#include "HyphaSpaceAppearance.h"
#include "HyphaSpaceMist.h"
#include "live_compare/CallbackWallClock.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <cmath>
#include <functional>

namespace hypha::space_live
{
// Message-thread owner. The timer never raises the 10 Hz public-meter/editor polling cadence.
// Each sample keeps its continuous coordinate; the small raster is a softened display surface,
// not a measurement histogram. Bilinear ink and a small blur avoid a visible quantization grid.
class Display : private juce::Timer, private juce::ComponentListener
{
public:
    static constexpr int refreshHz = 60;
    static constexpr int refreshIntervalMs = 1000 / refreshHz;
    Display (juce::Component& component, std::function<void()> repaint)
        : owner (component), invalidate (std::move (repaint))
    { buffers.reserve(); owner.addComponentListener (this); }
    ~Display() override
    {
        stopTimer(); if (source) source->setEnabled (false);
        clearAncestors(); owner.removeComponentListener (this);
    }
    void setSource (LiveTap* next)
    {
        if (source == next) return;
        if (source) source->setEnabled (false);
        source = next; busyRead = false; clear(); refreshVisibility();
    }
    bool attached() const noexcept { return source != nullptr; }
    void setPresented (bool next)
    { presented = next; refreshVisibility(); }
    void refreshVisibility()
    {
        const bool next = source != nullptr && presented && owner.isVisible() && owner.isEnabled()
                       && (owner.getPeer() == nullptr || (owner.isShowing() && nativeShowing (*owner.getPeer())));
        bool ancestorsVisible = true;
        for (auto* p = owner.getParentComponent(); p != nullptr; p = p->getParentComponent())
            ancestorsVisible = ancestorsVisible && p->isVisible();
        const bool showing = next && ancestorsVisible;
        if (source) source->setEnabled (showing);
        if (showing == isTimerRunning()) return;
        busyRead = false; clear();
        if (showing) startTimer (refreshIntervalMs); else stopTimer();
        invalidate();
    }
    // Deterministic frame entry shared by the real timer and native tests (no short sleeps).
    bool refresh (std::uint64_t nanos)
    {
        if (! source || ! source->enabled()) { busyRead = false; clear(); return false; }
        const bool moved = scale.tick(); // 倍率を上げる途中は、新しい標本が無くても描き直す
        rasterDirty = rasterDirty || moved;
        if (source->stillCurrent (snapshot, nanos)) { busyRead = false; return moved; }
        const auto result = source->read (pending, nanos);
        busyRead = result == Read::busy;
        // Contention cannot extend the lifetime of the last accepted audio callback.
        if (result == Read::empty || (result == Read::busy && snapshot.expired (nanos)))
        {
            const bool changed = ! snapshot.samples.empty(); clear(); return changed;
        }
        if (result == Read::busy || pending.revision == snapshot.revision) return moved;
        std::swap (pending, snapshot); scale.observe (space_mist::reachPeak (snapshot.samples));
        rasterDirty = true; return true;
    }
    const Snapshot& frame() const noexcept { return snapshot; }
    // 標本が無いか、全部が無音（−100 dBFS 未満）。
    bool dark() const noexcept { return ! (space_mist::reachPeak (snapshot.samples) > 0.0f); }
    float zoom() const noexcept { return scale.zoom; }
    bool running() const noexcept { return isTimerRunning(); }
    bool busyForCapture() const noexcept { return running() && busyRead; }

    void paint (juce::Graphics& g, juce::Rectangle<float> plot)
    {
        if (snapshot.samples.empty() || plot.isEmpty() || ! std::isfinite (plot.getWidth())) return;
        const auto dpi = g.getInternalContext().getPhysicalPixelScaleFactor();
        const auto scale = std::isfinite (dpi) && dpi > 0 ? dpi : 1.0f;
        constexpr float maximum = 1024.0f;
        const int pixels = juce::jmin (space_mist::gridMaximum,
            juce::roundToInt (juce::jlimit (32.0f, maximum, plot.getWidth() * scale)));
        if (rasterDirty || ! raster.isValid() || raster.getWidth() != pixels) buildRaster (pixels);
        if (raster.isValid())
        {
            // The 80 ms trace carries its own point alpha; do not inherit the
            // translucent outline's ink or alter subsequent graphics operations.
            juce::Graphics::ScopedSaveState saved (g);
            g.setOpacity (space_appearance::densityImageOpacity);
            g.setImageResamplingQuality (juce::Graphics::mediumResamplingQuality);
            g.drawImage (raster, plot);
        }
    }

private:
    void clear() { snapshot.samples.clear(); snapshot.revision = 0; raster = {}; rasterDirty = true; scale.reset(); }
    void timerCallback() override
    {
        refreshVisibility();
        if (isTimerRunning() && refresh (live_compare::callbackWallNanos())) invalidate();
    }
    void clearAncestors()
    {
        for (auto& ancestor : ancestors)
            if (auto* c = ancestor.getComponent()) c->removeComponentListener (this);
        ancestors.clear();
    }
    void componentVisibilityChanged (juce::Component&) override { refreshVisibility(); }
    void componentEnablementChanged (juce::Component&) override { refreshVisibility(); }
    void componentParentHierarchyChanged (juce::Component&) override
    {
        clearAncestors();
        for (auto* p = owner.getParentComponent(); p != nullptr; p = p->getParentComponent())
        { ancestors.emplace_back (p); p->addComponentListener (this); }
        refreshVisibility();
    }
    static bool nativeShowing (const juce::ComponentPeer&);
    void buildRaster (int pixels);
    juce::Component& owner;
    std::function<void()> invalidate;
    LiveTap* source = nullptr;
    bool presented = false, busyRead = false;
    Snapshot snapshot, pending;
    juce::Image raster;
    bool rasterDirty = true;
    space_mist::Buffers buffers;
    space_mist::Scale scale;
    std::vector<juce::Component::SafePointer<juce::Component>> ancestors;
};
}
