import pathlib
import unittest

ROOT = pathlib.Path(__file__).parents[1] / "src"


def contents(name):
    return (ROOT / name).read_text(encoding="utf-8")


class TimerWorkContracts(unittest.TestCase):
    def test_tracking_reuses_history_and_separate_peak(self):
        service = contents("PluginProcessorService.cpp").split("::serviceReferenceTracking()", 1)[1]
        self.assertEqual(service.count("pollMeterHistory ("), 1)
        self.assertIn("followAudition (history, referenceCurrentALevel().peak)", service)
        peak = contents("PluginProcessorReferenceLowerA.cpp").split("::referenceCurrentALevel()", 1)[1].split("\n}", 1)[0]
        self.assertIn("pollObservatoryFrame (frame)", peak)
        self.assertIn("liveALevel (frame, received, heartbeatLive(), isPlaying())", peak)
        self.assertNotIn("pollMeterHistory", peak)
        self.assertNotIn("yield", peak)

    def test_space_frame_keeps_storage_not_old_ink(self):
        header = contents("HyphaSpaceLiveDisplay.h")
        self.assertIn("std::swap (pending, snapshot); rasterDirty = true", header)
        self.assertIn("snapshot.samples.empty() || plot.isEmpty()", header)
        self.assertIn("snapshot.revision = 0; raster = {}; rasterDirty = true", header)
        raster = contents("HyphaSpacePainter.cpp").split("void Display::buildRaster", 1)[1]
        self.assertIn("if (! raster.isValid() || raster.getWidth() != pixels)", raster)
        self.assertIn("raster.duplicateIfShared()", raster)
        self.assertIn("std::memset (data.getLinePointer (y), 0", raster)
        self.assertIn("rasterDirty = false", raster)


if __name__ == "__main__":
    unittest.main()
