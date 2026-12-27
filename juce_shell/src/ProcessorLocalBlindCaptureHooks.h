// Included by PluginProcessorPairing.cpp: Bindings from processor to local Blind capture service.
hypha::local_blind::CaptureServiceHooks
KirinHyphaProcessorBase::localBlindCaptureHooks (KirinHyphaProcessorBase& processor)
{
    return {
        [&processor] (hypha::local_blind::ExactCaptureRequest& request)
            { return processor.pollLocalBlindCaptureRequest (request); },
        [&processor] (const std::string& requestId)
            { return processor.acknowledgeLocalBlindCaptureRequest (requestId); },
        [&processor] (const std::string& requestId)
            { return processor.localBlindCaptureIsArmed (requestId); },
        [&processor] (hypha::local_blind::ExactPairBinding& pair)
            { return processor.localBlindPairBinding (pair); },
        [&processor] (const auto& request, const auto& receipt, const auto& pcm,
                      std::string& sha256)
            { return processor.publishLocalBlindPreCapture (request, receipt, pcm, sha256); },
        [&processor] (const auto& request, auto failure)
            { return processor.publishLocalBlindPreFailure (request, failure); },
        [&processor] (const auto& request, auto& imported)
            { return processor.readLocalBlindPreCapture (request, imported); },
        [&processor] (const auto& request, auto& failure)
            { return processor.readLocalBlindPreFailure (request, failure); },
        [&processor] (const auto& request, const std::string& sha256)
            { return processor.acknowledgeLocalBlindPreCapture (request, sha256); },
        [&processor] (const auto& request, const std::string& sha256)
            { return processor.localBlindPreCaptureWasConsumed (request, sha256); },
        [&processor] (const auto& request)
            { processor.retireLocalBlindPreCapture (request); },
        [&processor] (const auto& request, const auto& post, const auto& pre)
            { return processor.acceptLocalBlindProductPair (request, post, pre); }
    };
}
