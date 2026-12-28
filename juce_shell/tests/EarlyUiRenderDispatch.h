// Included inside main after JUCE init; isolated modes precede the full suite.
    if (std::getenv ("HYPHA_METRIC_FACE_ONLY") != nullptr)
    {
        hypha::tests::verifyMetricFaceContract();
        return 0;
    }
    if (const auto result = hypha::tests::jobs14MeasureRenderArgv (argc, argv); result >= 0) return result;
    if (argc == 2 && std::string_view (argv[1]) == "--candidate-v2-notices-only")
    {
        KIRIN_REQUIRE (hypha::tests::candidate_v2_notices::verify());
        return 0;
    }
    if (argc == 2 && std::string_view (argv[1]) == "--all-surface-text-v3-only")
    {
        KIRIN_REQUIRE (hypha::tests::all_surface_text_v3::verify());
        return 0;
    }
    if (argc == 4 && std::string_view (argv[1]) == "--glance-capture")
        return hypha::tests::captureGlance (argv[2], argv[3]) ? 0 : 1;
    if (argc == 4 && std::string_view (argv[1]) == "--glance-pictures")
        return hypha::tests::writeGlancePictures (argv[2], juce::File (argv[3])) ? 0 : 1;
    if (argc == 3 && std::string_view (argv[1]) == "--timefig-pictures")
        return hypha::tests::writeTimefigPictures (juce::File (argv[2])) ? 0 : 1;
