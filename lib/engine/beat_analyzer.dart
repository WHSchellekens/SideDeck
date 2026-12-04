import 'dart:ffi';
import 'dart:io';
import 'dart:isolate';

import 'package:ffi/ffi.dart';
import 'package:flutter/services.dart';
import 'package:sidedeck/engine/native_lib.dart';

/// Settings > BPM range: analysis doubles or halves a tempo until it fits.
enum BpmRange {
  slow('70–140', 70, 140),
  standard('85–175', 85, 175),
  fast('98–195', 98, 195),
  faster('118–235', 118, 235);

  const BpmRange(this.label, this.min, this.max);

  final String label;
  final double min;
  final double max;

  String get key => '${min.round()}-${max.round()}';

  static BpmRange fromKey(String? key) => BpmRange.values.firstWhere(
        (r) => r.key == key,
        orElse: () => BpmRange.standard,
      );
}

/// The track analyzer. On Android the beat grid comes from the Beat This!
/// model (run by ONNX Runtime) and the key from libKeyFinder; elsewhere, or
/// when the model can't run, from Queen Mary.
class BeatAnalyzer {
  static const modelAsset = 'assets/models/beat_this_small.onnx';
  static const _channel = MethodChannel('sidedeck/audio');

  /// Hands the model to the engine and loads it off the UI thread. Returns
  /// the analyzer's name, which labels cached results: "queenmary" when the
  /// model can't run.
  static Future<String> prepare() async {
    if (Platform.isAndroid) {
      try {
        final loaded = await _channel.invokeMethod<bool>('loadOnnxRuntime') ?? false;
        if (loaded) {
          final data = await rootBundle.load(modelAsset);
          final bytes = data.buffer.asUint8List(data.offsetInBytes, data.lengthInBytes);
          final ptr = malloc<Uint8>(bytes.length);
          try {
            ptr.asTypedList(bytes.length).setAll(0, bytes);
            final lib = openDjEngine();
            lib.lookupFunction<Void Function(Pointer<Uint8>, Int32), void Function(Pointer<Uint8>, int)>(
              'dj_set_beat_model',
            )(ptr, bytes.length);
          } finally {
            malloc.free(ptr);
          }
          await Isolate.run(_prepareInIsolate);
        }
      } catch (_) {
        // Queen Mary analyzes.
      }
    }
    return name();
  }

  static int _prepareInIsolate() {
    final lib = openDjEngine();
    return lib.lookupFunction<Int32 Function(), int Function()>('dj_prepare_analyzer')();
  }

  /// "beatthis-small-1" while the beat model analyzes, else "queenmary".
  static String name() {
    try {
      final lib = openDjEngine();
      final fn = lib.lookupFunction<Pointer<Utf8> Function(), Pointer<Utf8> Function()>(
        'dj_analyzer_name',
      );
      return fn().toDartString();
    } catch (_) {
      return 'queenmary';
    }
  }

  static bool get usesBeatModel => name() != 'queenmary';

  static void setBpmRange(BpmRange range) {
    try {
      final lib = openDjEngine();
      lib.lookupFunction<Void Function(Float, Float), void Function(double, double)>(
        'dj_set_bpm_range',
      )(range.min, range.max);
    } catch (_) {}
  }
}
