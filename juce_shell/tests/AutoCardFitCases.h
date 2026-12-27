#pragma once
// AUTO の答えの文と 6 枚の札の字は、300%（900×600）の日英で切れない。
// Included by AutoResponseHeroCases.h inside its namespace.
inline void requireAllFit (observatory::View& view, const juce::StringArray& expected)
{
    using ::require;
    text_style::ShownTextLog ink;
    view.createComponentSnapshot (view.getLocalBounds());
    for (const auto& line : ink.texts())
    {
        if (ink.hasOverwideLine (line)) std::cout << "AUTO text does not fit: " << line << std::endl;
        const auto cut = line.endsWith (juce::String::fromUTF8 (u8"\u2026"));
        if (cut) std::cout << "AUTO text is cut: " << line << std::endl;
        KIRIN_REQUIRE (! ink.hasOverwideLine (line) && ! cut);
    }
    for (const auto& line : expected)
    {
        if (! ink.texts().contains (line))
        {
            std::cout << "AUTO text not drawn: " << line << std::endl;
            for (const auto& drawn : ink.texts()) if (drawn.length() > 20) std::cout << "  drawn: " << drawn << std::endl;
        }
        KIRIN_REQUIRE (ink.texts().contains (line));
    }
}
// 比べた値が 1 つも出ていない(0)・一部だけ(1)・全部(2)の M / S。
inline AutoSnapshot withLeaks (int leaks)
{
    auto a = withCards (quickList (bellDb, bellTones), false);
    for (auto& p : a.points)
        if (p.selection.recipeCode == 34u || p.selection.recipeCode == 35u)
            for (auto& band : p.spectrum)
            {
                if (leaks == 0) band[6] = std::numeric_limits<double>::quiet_NaN();
                if (leaks == 2) band[0] = 15.;
            }
    if (leaks == 2) a.rows[4].reading = "M/S 31/31 XT -120.00 dB";
    return a;
}
inline void verifyCardFit (observatory::View& view)
{
    const bool ja = i18n::current() == i18n::Language::japanese;
    const auto say = [ja] (const char* japanese, const char* english) { return juce::String::fromUTF8 (ja ? japanese : english); };
    const auto size = view.getLocalBounds();
    view.setSize (900, 600);
    view.setMeasureFilePresentation (71);
    for (int leaks = 0; leaks < 3; ++leaks)
    {
        const auto a = withLeaks (leaks);
        view.setAutoSnapshot (a);
        requireAllFit (view, { leaks == 0 ? say (u8"漏れは未測定", "No leakage value")
                               : leaks == 1 ? say (u8"漏れは一部だけ測定", "Leakage: partial")
                                            : say (u8"漏れ \u2212120.00 dB", u8"Leakage \u2212120.00 dB") });
    }
    view.setAutoSnapshot (withCards (quickList (compressorDb, compressorTones), true));
    requireAllFit (view, {});
    std::array<double, 31> down {}; std::array<double, 9> downTones {};
    down.fill (-6.); downTones.fill (-6.);
    view.setAutoSnapshot (quickList (down, downTones));
    requireAllFit (view, { say (u8"測定したどの周波数も 6.00 dB 小さくなりました。測定したどの音量でも同じです。",
                                "6.00 dB quieter at every frequency measured. The same at every level measured.") });
    // 44.1 kHz の掃引は 20 kHz に届かない。届く所が全部そろえば、答えの文は 48 kHz と同じに出る。
    for (const auto shift : { -6., 0. })
    {
        down.fill (shift); downTones.fill (shift); down[30] = std::numeric_limits<double>::quiet_NaN();
        auto cd = quickList (down, downTones);
        atCdRate (cd);
        view.setAutoSnapshot (cd);
        requireAllFit (view, { shift == 0. ? say (u8"音量の変化はありません。測定した周波数と音量のすべてで 0.0 dB。",
                                                  "Level unchanged: 0.0 dB at every frequency and level measured.")
                                           : say (u8"測定したどの周波数も 6.00 dB 小さくなりました。測定したどの音量でも同じです。",
                                                  "6.00 dB quieter at every frequency measured. The same at every level measured.") });
    }
    view.setAutoSnapshot (quickList (bellDb, bellTones));
    requireAllFit (view, { say (u8"測定内の最大は 1 kHz。5.95 dB 大きくなりました。測定したどの音量でも同じです。",
                                "Largest measured change: 5.95 dB louder at 1 kHz. The same at every level measured.") });
    // 高い所がいちばん変わる（周波数と量の字が長い）並び。
    std::array<double, 31> dark {}; std::array<double, 9> darkTones {};
    for (std::size_t i = 0; i < 31; ++i) dark[i] = -10. * std::log10 (1. + std::pow (sweepHz[i] / 6000., 4.));
    for (std::size_t i = 0; i < 9; ++i) darkTones[i] = -10. * std::log10 (1. + std::pow (std::array { 101., 1016., 8127. }[i / 3] / 6000., 4.));
    view.setAutoSnapshot (quickList (dark, darkTones));
    requireAllFit (view, {});
    // The right reads otherwise: the sentence names the left as well, and is still not cut.
    for (const bool high : { false, true })
    {
        auto uneven = high ? quickList (dark, darkTones) : quickList (bellDb, bellTones);
        KIRIN_REQUIRE (uneven.points.back().selection.recipeCode == 33);
        uneven.points.back().spectrum[17][2] = 3.;
        view.setAutoSnapshot (uneven);
        requireAllFit (view, high ? juce::StringArray() : juce::StringArray { say (
            u8"左（L）：測定内の最大は 1 kHz。5.95 dB 大きくなりました。測定したどの音量でも同じです。",
            "Left (L): Largest measured change: 5.95 dB louder at 1 kHz. The same at every level measured.") });
    }
    view.setSize (size.getWidth(), size.getHeight());
}
// ctest の道（絵の置き場が無くても確かめる）。
inline void verifyFit()
{
    auto view = std::make_unique<observatory::View> (observatory::Role::post);
    view->addToDesktop (juce::ComponentPeer::windowIsTemporary);
    view->setVisible (true);
    view->setDomain (observatory::Domain::measure);
    view->setSize (900, 600);
    view->setSignalSnapshot ({});
    view->restoreMeasureMode (0);
    view->onSignalRequest = [] (bool, auto, auto) {};
    view->onMeasureRequest = [] (const auto&) { return false; };
    view->restoreAutoPlan (0);
    view->syncProductPanel (true);
    view->readProductSnapshots = [] (auto&, auto&) { return false; };
    view->setSignalControls (71, true);
    for (const auto language : { i18n::Language::english, i18n::Language::japanese })
    {
        i18n::ScopedLanguage scoped (language);
        view->setMeasurePath (true, false, true);
        verifyCardFit (*view);
    }
}
