#pragma once
#include <cstdint>
#include <cmath>

namespace hypha::analysis_presentation
{
enum class Status { ready, busy, missing, wrongShape };
enum class Decision { current, held, unknown, empty };

struct Source
{
    std::uint64_t authority = 0, format = 0, engine = 0, reset = 0;
    bool valid() const noexcept { return format != 0 && engine != 0; }
    bool same (Source other) const noexcept
    { return valid() && other.valid() && authority == other.authority && format == other.format && engine == other.engine && reset == other.reset; }
};

// UI-only. An accepted value (including empty text) is not a new measurement on a busy read.
// Never use this for COPY, persistence, Watch publication or control.
template<class Value> class Gate
{
public:
    void clear() { armed = false; shown = Value {}; }
    Decision observe (Source source, Status status, bool active, double now, const Value& next)
    {
        if (!source.valid() || !std::isfinite (now)) { clear(); return Decision::empty; }
        if (armed && !source.same (accepted)) clear();
        if (!active)
        {
            clear();
            // A fresh stopped occupancy observation may still give the normal slot guidance.
            if (status == Status::ready) { shown = next; return Decision::current; }
            return Decision::empty;
        }
        if (status == Status::ready)
        {
            accepted = source; observedAt = now; shown = next; armed = true;
            return Decision::current;
        }
        if (status != Status::busy) { clear(); return Decision::empty; }
        if (armed && now >= observedAt && now - observedAt < 1000.0) return Decision::held;
        clear(); return Decision::unknown;
    }
    const Value& value() const noexcept { return shown; }
    double acceptedAt() const noexcept { return observedAt; }
private:
    Source accepted {};
    Value shown {};
    double observedAt = 0.0;
    bool armed = false;
};
}
