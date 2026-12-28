    namespace
    {
        std::uint64_t sourceFailure (const std::atomic<std::uint64_t>* status, std::uint64_t initial)
        {
            if (status == nullptr) return 0;
            const auto value = status->load (std::memory_order_acquire);
            return value == initial ? 0 : value == 0 ? 1 : value;
        }
        bool sameRevision (const RuntimeFileRevision& a, const RuntimeFileRevision& b)
        {
            return a.deviceId == b.deviceId && a.fileId == b.fileId && a.sizeBytes == b.sizeBytes
                && a.modifiedTimeNs == b.modifiedTimeNs && a.changedTimeNs == b.changedTimeNs;
        }
        std::int64_t hostLength (std::int64_t samples, double source, double host)
        {
            if (samples < 0 || source <= 0.0 || host <= 0.0) return -1;
            if (std::floor(source) == source && std::floor(host) == host)
                return high_quality_src::outputSample(samples, static_cast<std::int64_t>(source), static_cast<std::int64_t>(host));
            const double fractional = std::ceil(double(samples)*host/source);
            return std::isfinite(fractional) && fractional<double(std::numeric_limits<std::int64_t>::max())
                ? static_cast<std::int64_t>(fractional) : -1;
        }
    }
