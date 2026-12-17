// Included only inside the APP-enabled Mac POST processor class.
    hypha::app_compare::PostAppOutputWitness postAppOutputWitness;
    std::atomic<std::uint64_t> postAppReturnRequested {0}, postAppReturnAfterCallback {0};
    hypha::app_compare::PostAppHostFacts currentPostAppHostFacts() const noexcept;
