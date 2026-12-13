package com.tanmay.deskmascot

import android.annotation.SuppressLint
import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.media.AudioFormat
import android.media.AudioRecord
import android.media.MediaRecorder
import android.os.SystemClock
import android.util.Size
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.core.content.ContextCompat
import androidx.lifecycle.LifecycleOwner
import com.google.mlkit.vision.common.InputImage
import com.google.mlkit.vision.face.FaceDetection
import com.google.mlkit.vision.face.FaceDetectorOptions
import kotlin.math.abs
import kotlin.math.atan2
import kotlin.math.roundToInt
import kotlin.math.sqrt

/** Tilt -> "L x,y" (eyes follow the phone), shake -> "S". */
class Motion(ctx: Context, private val send: (String) -> Unit) : SensorEventListener {
    private val sm = ctx.getSystemService(Context.SENSOR_SERVICE) as SensorManager
    var tilt = false; set(v) { field = v; base = null; update() }
    var shake = false; set(v) { field = v; update() }
    private var base: Float? = null
    private var lastMsg = ""; private var lastAt = 0L; private var lastShake = 0L

    private fun update() {
        sm.unregisterListener(this)
        if (tilt) sm.getDefaultSensor(Sensor.TYPE_GRAVITY)?.let { sm.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME) }
        if (shake) (sm.getDefaultSensor(Sensor.TYPE_LINEAR_ACCELERATION) ?: sm.getDefaultSensor(Sensor.TYPE_ACCELEROMETER))
            ?.let { sm.registerListener(this, it, SensorManager.SENSOR_DELAY_GAME) }
    }

    override fun onSensorChanged(e: SensorEvent) {
        val now = SystemClock.elapsedRealtime()
        when (e.sensor.type) {
            Sensor.TYPE_GRAVITY -> {
                val side = Math.toDegrees(atan2(e.values[0].toDouble(), e.values[2].toDouble())).toFloat()   // left/right
                val front = Math.toDegrees(atan2(e.values[1].toDouble(), e.values[2].toDouble())).toFloat()  // forward/back
                if (base == null) base = front                                   // the starting position is the middle
                val x = (-side / 3).roundToInt().coerceIn(-10, 10)
                val y = ((base!! - front) / 4).roundToInt().coerceIn(-6, 6)
                val msg = "L$x,$y"
                if ((msg != lastMsg && now - lastAt > 120) || now - lastAt > 1000) { lastMsg = msg; lastAt = now; send(msg) }
            }
            else -> {
                var g = sqrt(e.values[0] * e.values[0] + e.values[1] * e.values[1] + e.values[2] * e.values[2])
                if (e.sensor.type == Sensor.TYPE_ACCELEROMETER) g = abs(g - 9.81f)
                if (g > 18 && now - lastShake > 3000) { lastShake = now; send("S") }
            }
        }
    }
    override fun onAccuracyChanged(s: Sensor?, a: Int) {}
    fun stop() { tilt = false; shake = false }
}

/** Microphone: sharp clap -> "N", talking -> "V1".."V9" while you talk and "V0" when you stop. */
class Mic(private val send: (String) -> Unit, private val onLevel: (Float, Boolean) -> Unit) {
    var clap = false; set(v) { field = v; update() }
    var talk = false; set(v) { field = v; if (!v && speaking) { speaking = false; send("V0") }; update() }
    @Volatile private var running = false
    private var thread: Thread? = null
    private var speaking = false

    private fun update() { if ((clap || talk) && !running) start() else if (!clap && !talk) running = false }

    @SuppressLint("MissingPermission")
    private fun start() {
        running = true
        thread = Thread {
            val rate = 16000
            val size = maxOf(AudioRecord.getMinBufferSize(rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT), 2048)
            val rec = try { AudioRecord(MediaRecorder.AudioSource.MIC, rate, AudioFormat.CHANNEL_IN_MONO, AudioFormat.ENCODING_PCM_16BIT, size) }
                      catch (e: Exception) { running = false; return@Thread }
            if (rec.state != AudioRecord.STATE_INITIALIZED) { running = false; return@Thread }
            rec.startRecording()
            val buf = ShortArray(512)
            var avg = 0.0; var floor = 0.01; var lastClap = 0L; var voiceSince = 0L; var quietSince = 0L
            var lastV = 0; var lastVt = 0L
            while (running) {
                val n = rec.read(buf, 0, buf.size); if (n <= 0) continue
                var sum = 0.0; var zc = 0
                for (i in 0 until n) { val v = buf[i] / 32768.0; sum += v * v; if (i > 0 && (buf[i] >= 0) != (buf[i - 1] >= 0)) zc++ }
                val rms = sqrt(sum / n); val zcr = zc.toDouble() / n
                val voicey = zcr in 0.01..0.25                                   // speech, not hiss or a click
                val now = SystemClock.elapsedRealtime()
                if (!speaking) floor = floor * 0.98 + minOf(rms, 0.05) * 0.02  // learn the room's background noise
                if (clap && rms > 0.25 && rms > avg * 4 && !(speaking && now - voiceSince > 300) && now - lastClap > 2000) { lastClap = now; send("N") }
                if (talk) {
                    val loud = rms > maxOf(0.02, floor * 3) && voicey
                    if (loud) { quietSince = 0; if (voiceSince == 0L) voiceSince = now; if (!speaking && now - voiceSince > 250) speaking = true }
                    else {
                        if (quietSince == 0L) quietSince = now
                        if (!speaking && now - quietSince > 200) voiceSince = 0
                        if (speaking && now - quietSince > 600) { speaking = false; voiceSince = 0; lastV = 0; send("V0") }
                    }
                    if (speaking) {
                        val lv = (rms * 60).roundToInt().coerceIn(1, 9)
                        if ((lv != lastV && now - lastVt > 150) || now - lastVt > 400) { lastV = lv; lastVt = now; send("V$lv") }
                    }
                }
                avg = avg * 0.95 + rms * 0.05
                onLevel(minOf(1f, (rms * 4).toFloat()), speaking)
            }
            rec.stop(); rec.release()
            onLevel(0f, false)
        }.also { it.start() }
    }
    fun stop() { clap = false; talk = false }
}

/** Front camera + on-phone face finder: eyes follow your face ("L"), "F1"/"F0" when you appear/leave. */
class FaceFollow(private val ctx: Context, private val owner: LifecycleOwner, private val send: (String) -> Unit) {
    private var provider: ProcessCameraProvider? = null
    // created only when the camera is first turned on (and never crashes the app if it can't load)
    private val detector by lazy { FaceDetection.getClient(FaceDetectorOptions.Builder()
        .setPerformanceMode(FaceDetectorOptions.PERFORMANCE_MODE_FAST).setMinFaceSize(0.15f).build()) }
    private var seen = false; private var lastSeen = 0L; private var lastSend = 0L

    fun start(preview: PreviewView, onError: (String) -> Unit = {}) {
        try { detector } catch (e: Exception) { onError("Face finder unavailable (needs Google Play services)"); return }
        val f = ProcessCameraProvider.getInstance(ctx)
        f.addListener({
            val p = f.get(); provider = p
            val pv = Preview.Builder().build().also { it.setSurfaceProvider(preview.surfaceProvider) }
            @Suppress("DEPRECATION")
            val an = ImageAnalysis.Builder().setTargetResolution(Size(320, 240))
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST).build()
            an.setAnalyzer(ContextCompat.getMainExecutor(ctx)) { proxy ->
                val media = proxy.image
                if (media == null) { proxy.close(); return@setAnalyzer }
                val rot = proxy.imageInfo.rotationDegrees
                val w = if (rot % 180 == 0) proxy.width else proxy.height
                val h = if (rot % 180 == 0) proxy.height else proxy.width
                detector.process(InputImage.fromMediaImage(media, rot))
                    .addOnSuccessListener { faces ->
                        val now = SystemClock.elapsedRealtime()
                        val face = faces.maxByOrNull { it.boundingBox.width() }
                        if (face != null) {
                            val cx = face.boundingBox.exactCenterX() / w; val cy = face.boundingBox.exactCenterY() / h
                            val x = ((cx - 0.5f) * -24).roundToInt().coerceIn(-10, 10)
                            val y = ((cy - 0.45f) * 16).roundToInt().coerceIn(-6, 6)
                            if (now - lastSend > 120) { lastSend = now; send("L$x,$y") }
                            lastSeen = now; if (!seen) { seen = true; send("F1") }
                        } else if (seen && now - lastSeen > 3000) { seen = false; send("F0") }
                    }
                    .addOnCompleteListener { proxy.close() }
            }
            try {
                p.unbindAll()
                p.bindToLifecycle(owner, CameraSelector.DEFAULT_FRONT_CAMERA, pv, an)
            } catch (_: Exception) {}
        }, ContextCompat.getMainExecutor(ctx))
    }
    fun stop() { provider?.unbindAll(); if (seen) { seen = false; send("F0") } }
}
