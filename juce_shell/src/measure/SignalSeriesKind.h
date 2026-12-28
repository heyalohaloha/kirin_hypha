#pragma once
// Included inside plot (SignalResultPainter.cpp). What a SIGNAL series holds, for the card beside
// the figure and for the list alike: PRE and POST with their difference, the transfer POST / PRE,
// or one value.
inline bool isPairedSeries (const ResultSeries& series)
{
    return series.metric == Metric::staticDb || series.metric == Metric::envelopeDb
        || (series.metric == Metric::impulse && (series.reference == "STEP" || series.reference.startsWith ("BURST")))
        || (series.metric == Metric::loudness && series.reference != "INTERSAMPLE");
}
inline bool isTransferSeries (const ResultSeries& series)
{
    return series.metric == Metric::responseDb || series.metric == Metric::phaseRad || series.metric == Metric::delayMs;
}
