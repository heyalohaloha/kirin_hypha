// Internal implementation fragment; included at its original scope.
#ifdef KIRIN_METRIC_FACE_STANDALONE
int main (int argc, char** argv)
{
    try
    {
        const juce::ScopedJuceInitialiser_GUI initialise;
        if (argc > 1)
        {
           #if JUCE_WINDOWS
            ::_putenv_s ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR",argv[1]);
           #else
            ::setenv ("KIRIN_HYPHA_COMPOSITE_PREVIEW_DIR",argv[1],1);
           #endif
        }
        hypha::tests::verifyMetricFaceContract();
        std::cout << "Metric real View contracts passed\n"; return 0;
    }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
#endif
