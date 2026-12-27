#pragma once

#include <cstddef>
#include <vector>

namespace hypha::measure_face
{
struct ReasonParagraphPlacement
{
    float fullHeight;
    int width;
};

struct ReasonPlacement
{
    std::vector<ReasonParagraphPlacement> paragraphs;
    float gap = 0.0f;
};

// Relative geometry only. Paint retains its previous absolute y accumulation,
// rounding, current clip, and height check at the point of drawing.
template <class Paragraphs, class HeightAt>
ReasonPlacement measureReasonPlacement (const Paragraphs& paragraphs, int width, HeightAt&& heightAt)
{
    ReasonPlacement out;
    out.paragraphs.reserve (static_cast<std::size_t> (paragraphs.size()));
    float sum = 0.0f;
    for (const auto& paragraph : paragraphs)
    {
        const auto full = heightAt (paragraph, width);
        out.paragraphs.push_back ({ full, width });
        sum += full;
    }
    if (paragraphs.size() > 1)
    {
        const auto extra = (heightAt (paragraphs.joinIntoString ("\n"), width) - sum)
                          / float (paragraphs.size() - 1);
        out.gap = extra > 0.0f ? extra : 0.0f;
    }
    std::size_t index = 0;
    for (const auto& paragraph : paragraphs)
    {
        auto& placement = out.paragraphs[index++];
        for (auto w = width - 2; w >= width * 3 / 5 && heightAt (paragraph, w) <= placement.fullHeight; w -= 2)
            placement.width = w;
    }
    return out;
}
} // namespace hypha::measure_face
