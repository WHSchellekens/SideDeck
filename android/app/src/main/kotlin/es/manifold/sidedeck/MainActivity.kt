package es.manifold.sidedeck

import android.content.Context
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.WindowManager
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.EventChannel
import io.flutter.plugin.common.MethodChannel
import java.util.concurrent.Executors

class MainActivity : FlutterActivity() {
    private var usbHotplug: UsbHotplug? = null
    private val mainHandler = Handler(Looper.getMainLooper())
    // startAndVerify() can sleep; keep that off the Flutter/UI thread.
    private val usbExecutor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "sidedeck-usb-ctrl")
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        keepScreenOn()
    }

    override fun onResume() {
        super.onResume()
        keepScreenOn()
    }

    override fun onFlutterUiDisplayed() {
        super.onFlutterUiDisplayed()
        keepScreenOn()
    }

    private fun keepScreenOn() {
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.decorView.keepScreenOn = true
        findViewById<android.view.View>(android.R.id.content)?.keepScreenOn = true
    }

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        val messenger = flutterEngine.dartExecutor.binaryMessenger
        MethodChannel(messenger, "sidedeck/audio")
            .setMethodCallHandler { call, result ->
                when (call.method) {
                    "usbOutputDevice" -> result.success(findUsbOutput(this))
                    "startUsbPlayback" -> {
                        val handle = (call.argument<Number>("handle") ?: 0).toLong()
                        val deviceId = call.argument<Int>("deviceId") ?: 0
                        val channels = call.argument<Int>("channels") ?: 4
                        val bufferMode = call.argument<String>("bufferMode")
                        val appCtx = applicationContext
                        usbExecutor.execute {
                            val map = UsbPlayer.start(appCtx, handle, deviceId, channels, bufferMode)
                            mainHandler.post { result.success(map) }
                        }
                    }
                    // Cheap reads (no locks), fine on the main thread.
                    "usbStats" -> result.success(UsbPlayer.stats())
                    "mediaVolume" -> result.success(
                        UsbDevices.mediaVolume(getSystemService(Context.AUDIO_SERVICE) as AudioManager),
                    )
                    "raiseMediaVolume" -> {
                        UsbDevices.raiseMediaVolume(getSystemService(Context.AUDIO_SERVICE) as AudioManager)
                        result.success(null)
                    }
                    // The analyzer's ONNX Runtime, loaded into the app's linker namespace
                    // so the engine's dlopen("libonnxruntime.so") finds it. Off the main
                    // thread: it is a large library. False means Queen Mary analyzes.
                    "loadOnnxRuntime" -> {
                        Thread({
                            val ok = try {
                                System.loadLibrary("onnxruntime")
                                true
                            } catch (e: Throwable) {
                                Log.w("sidedeck", "onnxruntime not loaded: $e")
                                false
                            }
                            mainHandler.post { result.success(ok) }
                        }, "sidedeck-ort-load").start()
                    }
                    "startSidekickListen" -> {
                        val handle = (call.argument<Number>("handle") ?: 0).toLong()
                        val appCtx = applicationContext
                        usbExecutor.execute {
                            val map = SidekickLink.startCapture(appCtx, handle)
                            mainHandler.post { result.success(map) }
                        }
                    }
                    "stopSidekickListen" -> {
                        usbExecutor.execute {
                            SidekickLink.stopCapture()
                            mainHandler.post { result.success(null) }
                        }
                    }
                    "stopUsbPlayback" -> {
                        usbExecutor.execute {
                            UsbPlayer.stop()
                            mainHandler.post { result.success(null) }
                        }
                    }
                    else -> result.notImplemented()
                }
            }
        val hotplug = UsbHotplug(this)
        usbHotplug = hotplug
        UsbPlayer.setUnexpectedStopListener { id, name ->
            hotplug.emit(
                mapOf(
                    "event" to "playback_stopped",
                    "id" to id,
                    "channels" to 0,
                    "name" to name,
                ),
            )
        }
        EventChannel(messenger, "sidedeck/usb").setStreamHandler(hotplug)
        SidekickLink.attach(this)
        EventChannel(messenger, "sidedeck/midi").setStreamHandler(SidekickLink)
    }

    override fun onDestroy() {
        SidekickLink.shutdown()
        UsbPlayer.setUnexpectedStopListener(null)
        usbHotplug?.stop()
        usbHotplug = null
        UsbPlayer.stop()
        usbExecutor.shutdownNow()
        super.onDestroy()
    }

    /** Android 14+ reports the configurations a USB output stream can be opened with. */
    private fun mixerAttributesOf(am: AudioManager, device: AudioDeviceInfo): String {
        if (Build.VERSION.SDK_INT < 34) return ""
        return try {
            am.getSupportedMixerAttributes(device).joinToString("; ") {
                "${it.format.channelCount}ch enc=${it.format.encoding} sr=${it.format.sampleRate}"
            }
        } catch (_: Exception) {
            ""
        }
    }

    private fun findUsbOutput(context: Context): Map<String, Any> {
        val am = context.getSystemService(Context.AUDIO_SERVICE) as AudioManager
        if (Log.isLoggable("sidedeck", Log.DEBUG)) {
            for (d in am.getDevices(AudioManager.GET_DEVICES_OUTPUTS)) {
                Log.d(
                    "sidedeck",
                    "audio out id=${d.id} type=${d.type} name=${d.productName} " +
                        "maxCh=${UsbDevices.maxChannels(am, d)} " +
                        "counts=[${d.channelCounts.joinToString()}] " +
                        "indexMasks=[${d.channelIndexMasks.joinToString { "0x" + Integer.toHexString(it) }}] " +
                        "rates=[${d.sampleRates.joinToString()}] usb=${UsbDevices.isUsbOutput(d)} " +
                        "mixer=[${mixerAttributesOf(am, d)}]",
                )
            }
        }
        val best = UsbDevices.findBest(am)
        return mapOf(
            "id" to (best?.first?.id ?: 0),
            "channels" to (best?.second ?: 0),
            "name" to (best?.first?.productName?.toString() ?: ""),
        )
    }
}
