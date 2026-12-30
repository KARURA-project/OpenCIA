# openCIA C++ API

Include `<opencia/opencia.hpp>` and link `opencia::opencia`. The optional
GUI functions use `<opencia/gui.hpp>` and `opencia::gui`.

1. Configure opencia::DetectorParams or load settings with opencia::load_params().
2. Keep one opencia::Detector per stream and call opencia::Detector::detect_file()
   for an image file or opencia::Detector::detect() for a frame.
3. Check opencia::DetectionResult::ok() before reading detections. An empty list
   can be a successful result. Positions use the original image coordinates.

コア API は `<opencia/opencia.hpp>` にまとまっています。カメラごとに検出器を作り、
各フレームの処理後に `ok()` で成否を確認します。検出数が 0 件でも処理は成功している場合があります。
座標は元画像の画素単位です。
