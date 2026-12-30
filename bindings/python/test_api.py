"""Run from the repository root after installing the extension."""
import unittest
import opencia


class DetectionTest(unittest.TestCase):
    def test_results_own_their_data(self):
        detector = opencia.Detector("config/red_ellipses.yaml")
        found = detector.detect_file("samples/red_markers.jpg")
        self.assertEqual(len(found), 4)
        self.assertFalse(detector.detect_file("samples/arrow_scene.jpg"))
        del detector
        self.assertEqual(found[0].shape, "ellipse")
        self.assertGreater(found[0].score, 0.9)
        self.assertAlmostEqual(found[0].centroid[0], 330, delta=2)

    def test_errors(self):
        with self.assertRaises(ValueError):
            opencia.Detector("missing.yaml")
        with self.assertRaises(RuntimeError):
            opencia.Detector().detect_file("missing.jpg")


if __name__ == "__main__":
    unittest.main()
