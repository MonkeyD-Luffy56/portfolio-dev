package com.tanmay.deskmascot

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.ImageDecoder
import android.graphics.drawable.GradientDrawable
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.speech.tts.TextToSpeech
import android.text.InputType
import android.view.Gravity
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import android.widget.*
import androidx.activity.ComponentActivity
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.view.PreviewView
import androidx.core.content.ContextCompat
import androidx.lifecycle.lifecycleScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.text.SimpleDateFormat
import java.util.*
import java.util.concurrent.atomic.AtomicInteger

class MainActivity : ComponentActivity() {
    private val CHAT_URL = "https://tanmay-shivsharan.vercel.app/api/chat"
    private val BG = 0xFF09090B.toInt(); private val CARD = 0xFF16161A.toInt(); private val LINE = 0xFF2A2A30.toInt()
    private val INK = 0xFFF2F2F4.toInt(); private val MUTE = 0xFF9A9AA4.toInt()

    private lateinit var ble: Ble
    private lateinit var motion: Motion
    private lateinit var mic: Mic
    private lateinit var faceFollow: FaceFollow
    private var tts: TextToSpeech? = null
    private val prefs by lazy { getSharedPreferences("deskmascot", Context.MODE_PRIVATE) }

    private lateinit var face: FaceView
    private lateinit var stateText: TextView
    private lateinit var connectBtn: Button
    private lateinit var sMood: TextView; private lateinit var sTemp: TextView; private lateinit var sTime: TextView
    private lateinit var chatLog: LinearLayout
    private lateinit var askIn: EditText; private lateinit var passRow: LinearLayout
    private lateinit var level: ProgressBar
    private lateinit var camPreview: PreviewView
    private lateinit var crop: CropView; private lateinit var cropRow: LinearLayout
    private lateinit var picBar: ProgressBar; private lateinit var picNote: TextView
    private val themeDots = mutableListOf<View>()
    private val accentViews = mutableListOf<View>()

    private var theme = 0; private var mood = 0; private var muted = false
    private var tempTxt = ""; private var timeTxt = ""
    private val history = mutableListOf<Pair<String, String>>()
    private var speakOut = true
    @Volatile private var sendingPic = false
    private val pending = AtomicInteger(0)
    private var pendingAfterPermission: (() -> Unit)? = null

    private val permLauncher = registerForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { r ->
        val run = pendingAfterPermission; pendingAfterPermission = null
        if (r.values.all { it }) run?.invoke() else toast("Permission needed for that feature")
    }
    private val pickPhoto = registerForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        if (uri == null) return@registerForActivityResult
        try {
            val bmp = ImageDecoder.decodeBitmap(ImageDecoder.createSource(contentResolver, uri)) { d, info, _ ->
                val m = maxOf(info.size.width, info.size.height); if (m > 1600) d.setTargetSampleSize(m / 1600 + 1)
                d.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
            }
            crop.bitmap = bmp; cropRow.visibility = View.VISIBLE; crop.visibility = View.VISIBLE
            picNote.text = "Drag to move, pinch to zoom. The circle is what the eye shows."
        } catch (e: Exception) { picNote.text = "That photo could not be opened." }
    }

    // ---------------------------------------------------------------- setup
    override fun onCreate(saved: Bundle?) {
        super.onCreate(saved)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        window.statusBarColor = BG; window.navigationBarColor = BG
        theme = prefs.getInt("theme", 0)
        ble = Ble(this, ::onBleState, ::onStatus)
        motion = Motion(this) { send(it) }
        mic = Mic({ send(it) }) { lv, talking -> runOnUiThread { level.progress = (lv * 100).toInt() } }
        faceFollow = FaceFollow(this, this) { send(it) }
        tts = TextToSpeech(this) { if (it == TextToSpeech.SUCCESS) tts?.apply { setPitch(1.6f); setSpeechRate(1.05f) } }
        setContentView(buildUi())
        applyTheme()
    }

    override fun onDestroy() {
        motion.stop(); mic.stop(); faceFollow.stop(); ble.disconnect(); tts?.shutdown()
        super.onDestroy()
    }

    // ---------------------------------------------------------------- Bluetooth
    private fun blePerms(): Array<String> = if (Build.VERSION.SDK_INT >= 31)
        arrayOf(Manifest.permission.BLUETOOTH_SCAN, Manifest.permission.BLUETOOTH_CONNECT)
        else arrayOf(Manifest.permission.ACCESS_FINE_LOCATION)

    private fun withPerms(perms: Array<String>, run: () -> Unit) {
        val missing = perms.filter { ContextCompat.checkSelfPermission(this, it) != PackageManager.PERMISSION_GRANTED }
        if (missing.isEmpty()) run() else { pendingAfterPermission = run; permLauncher.launch(missing.toTypedArray()) }
    }

    /** True if we already have the permission; otherwise flips the switch off, asks, and flips it back on if granted. */
    private fun askFor(perm: String, sw: Switch): Boolean {
        if (ContextCompat.checkSelfPermission(this, perm) == PackageManager.PERMISSION_GRANTED) return true
        sw.post { sw.isChecked = false }
        pendingAfterPermission = { sw.isChecked = true }
        permLauncher.launch(arrayOf(perm))
        return false
    }

    private fun onConnectTap() {
        if (ble.connected) { ble.disconnect(); return }
        withPerms(blePerms()) {
            if (!ble.bluetoothOn()) { toast("Turn Bluetooth on first"); return@withPerms }
            ble.connect()
        }
    }

    private fun onBleState(connected: Boolean, text: String) {
        stateText.text = text
        connectBtn.text = if (connected) "Disconnect" else "Connect"
        (stateText.compoundDrawables[0] as? GradientDrawable)?.setColor(if (connected) 0xFF46D37A.toInt() else 0xFF555555.toInt())
        if (connected) send("T" + localSeconds())
    }

    private fun onStatus(s: String) {
        val p = s.split(",").mapNotNull { it.trim().toIntOrNull() }
        if (p.size < 5) return
        mood = p[0]; muted = p[3] == 1
        if (p[1] != theme) { theme = p[1]; prefs.edit().putInt("theme", theme).apply(); applyTheme() }
        face.mood = mood
        sMood.text = MOOD_NAMES.getOrElse(mood) { "–" }
        tempTxt = if (p[2] <= -9000) "" else "%.1f C".format(p[2] / 10f)
        sTemp.text = if (tempTxt.isEmpty()) "–" else "%.1f°".format(p[2] / 10f)
        val h = p[4] / 60; val m = p[4] % 60
        timeTxt = "%d:%02d %s".format(if (h % 12 == 0) 12 else h % 12, m, if (h < 12) "AM" else "PM")
        sTime.text = timeTxt.dropLast(3)
    }

    private fun localSeconds(): Long {
        val now = System.currentTimeMillis()
        return (now + TimeZone.getDefault().getOffset(now)) / 1000
    }

    /** Fire-and-forget command. Sensor updates are dropped while the link is busy or a photo is going over. */
    fun send(cmd: String) {
        if (!ble.connected) return
        if (sendingPic && cmd[0] in "LVNSF") return
        if (cmd[0] == 'L' && pending.get() > 2) return
        pending.incrementAndGet()
        lifecycleScope.launch { try { ble.command(cmd) } finally { pending.decrementAndGet() } }
    }

    // ---------------------------------------------------------------- chat
    private fun ask(text: String) {
        val pass = prefs.getString("pass", "") ?: ""
        if (pass.isEmpty()) { passRow.visibility = View.VISIBLE; bubble("err", "Enter your passcode first."); return }
        bubble("me", text); askIn.setText("")
        val wait = bubble("hint", "thinking…"); send("M6")
        lifecycleScope.launch {
            val result = withContext(Dispatchers.IO) {
                try {
                    val body = JSONObject().put("pass", pass).put("message", text)
                        .put("history", JSONArray().apply { history.forEach { put(JSONObject().put("role", it.first).put("text", it.second)) } })
                        .put("context", JSONObject().put("time", timeTxt.ifEmpty { SimpleDateFormat("h:mm a", Locale.US).format(Date()) })
                            .put("temp", tempTxt).put("mood", MOOD_NAMES.getOrElse(mood) { "Normal" }))
                    val c = URL(CHAT_URL).openConnection() as HttpURLConnection
                    c.requestMethod = "POST"; c.doOutput = true; c.connectTimeout = 15000; c.readTimeout = 30000
                    c.setRequestProperty("Content-Type", "application/json")
                    c.outputStream.use { it.write(body.toString().toByteArray()) }
                    val code = c.responseCode
                    val txt = (if (code < 400) c.inputStream else c.errorStream)?.bufferedReader()?.readText() ?: "{}"
                    code to JSONObject(txt)
                } catch (e: Exception) { -1 to JSONObject() }
            }
            chatLog.removeView(wait)
            val (code, j) = result
            when {
                code == -1 -> { bubble("err", "No internet connection."); send("M0") }
                code == 401 -> { prefs.edit().remove("pass").apply(); passRow.visibility = View.VISIBLE; bubble("err", "Wrong passcode, try again."); send("M0") }
                code != 200 -> { bubble("err", j.optString("error", "The chat server did not answer.")); send("M0") }
                else -> {
                    val reply = j.optString("text", "..."); val m = j.optString("mood", "normal")
                    history += "user" to text; history += "model" to "[$m] $reply"
                    while (history.size > 10) history.removeAt(0)
                    bubble("bot", reply); toScreen(reply)
                    val idx = listOf("normal", "happy", "love", "surprised", "dizzy", "sleepy", "confused").indexOf(m).coerceAtLeast(0)
                    send("M$idx")
                    if (speakOut) tts?.speak(reply, TextToSpeech.QUEUE_FLUSH, null, "reply")
                }
            }
        }
    }

    /** The reply as typed subtitles on the mascot (plain letters only, 70 characters max). */
    private fun toScreen(t0: String) {
        var t = t0.replace(Regex("[‘’]"), "'").replace(Regex("[“”]"), "\"").replace(Regex("[–—]"), "-")
            .replace(Regex("[^\\x20-\\x7e]"), "").trim()
        if (t.length > 70) t = t.take(67).trimEnd() + "..."
        face.showSubtitle(t)
        lifecycleScope.launch {
            ble.command("X", true)
            t.chunked(19).forEach { ble.command("W$it", true) }
            ble.command("Y", true)
        }
    }

    // ---------------------------------------------------------------- photo
    private fun sendPhoto() {
        val bytes = crop.crop565() ?: return
        if (!ble.connected || !ble.hasPictures) { picNote.text = "Connect to the mascot first (and upload the newest sketch)."; return }
        if (sendingPic) { picNote.text = "Still sending the last photo…"; return }
        sendingPic = true; picNote.text = "Sending photo…"; picBar.progress = 0
        val t0 = SystemClock.elapsedRealtime()
        lifecycleScope.launch {
            var ok = ble.command("K", true) && ble.command("I120,120,0,2,1", true)
            var i = 0
            var size = ble.chunk
            while (ok && i < bytes.size) {
                val part = bytes.copyOfRange(i, minOf(bytes.size, i + size))
                var sent = ble.pictureBytes(part) || ble.pictureBytes(part)           // one retry
                if (!sent && size > 20) { size = 20; continue }                     // link only takes small pieces
                ok = sent
                if (ok) { i += part.size; picBar.progress = i * 100 / bytes.size }
            }
            sendingPic = false
            picNote.text = if (ok) "Shown in %.1f s. It stays for a minute.".format((SystemClock.elapsedRealtime() - t0) / 1000f)
                           else "The mascot stopped answering. Tap Disconnect, then Connect again."
        }
    }

    // ---------------------------------------------------------------- UI
    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()
    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_SHORT).show()
    private fun round(color: Int, r: Int = 14, stroke: Int = LINE) = GradientDrawable().apply {
        setColor(color); cornerRadius = dp(r).toFloat(); setStroke(dp(1), stroke)
    }
    private fun lp(w: Int = ViewGroup.LayoutParams.MATCH_PARENT, h: Int = ViewGroup.LayoutParams.WRAP_CONTENT, top: Int = 0) =
        LinearLayout.LayoutParams(w, h).apply { topMargin = dp(top) }

    private fun text(s: String, size: Float = 16f, color: Int = INK, bold: Boolean = false) = TextView(this).apply {
        text = s; textSize = size; setTextColor(color); if (bold) setTypeface(typeface, android.graphics.Typeface.BOLD)
    }
    private fun heading(s: String) = text(s, 13f, MUTE, true).apply { layoutParams = lp(top = 24).apply { bottomMargin = dp(8) } }
    private fun button(s: String, accent: Boolean = false, onClick: () -> Unit) = Button(this).apply {
        text = s; isAllCaps = false; textSize = 15f; setTextColor(if (accent) 0xFF111111.toInt() else INK)
        background = round(if (accent) THEMES[theme].second else CARD); minHeight = dp(52)
        stateListAnimator = null; setOnClickListener { onClick() }
        if (accent) accentViews += this
    }
    private fun row(vararg views: View, top: Int = 8) = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL; layoutParams = lp(top = top)
        views.forEachIndexed { i, v -> addView(v, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f).apply { if (i > 0) marginStart = dp(8) }) }
    }
    private fun toggleRow(title: String, sub: String, onToggle: (Boolean, Switch) -> Unit) = LinearLayout(this).apply {
        orientation = LinearLayout.HORIZONTAL; gravity = Gravity.CENTER_VERTICAL; background = round(CARD)
        setPadding(dp(14), dp(12), dp(14), dp(12)); layoutParams = lp(top = 8)
        addView(LinearLayout(context).apply {
            orientation = LinearLayout.VERTICAL
            addView(text(title, 16f, INK, true)); addView(text(sub, 13f, MUTE))
        }, LinearLayout.LayoutParams(0, ViewGroup.LayoutParams.WRAP_CONTENT, 1f))
        val sw = Switch(context)
        sw.setOnCheckedChangeListener { _, on -> onToggle(on, sw) }
        addView(sw)
    }

    private fun bubble(kind: String, s: String): View {
        val t = text(s, 15f, if (kind == "me") 0xFF111111.toInt() else if (kind == "err") 0xFFFF9A8A.toInt() else if (kind == "hint") MUTE else INK)
        t.setPadding(dp(12), dp(8), dp(12), dp(8))
        if (kind == "me") t.background = round(THEMES[theme].second, 14, THEMES[theme].second)
        if (kind == "bot") t.background = round(0xFF24242A.toInt(), 14, 0xFF24242A.toInt())
        val params = LinearLayout.LayoutParams(ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT).apply {
            topMargin = dp(6); gravity = when (kind) { "me" -> Gravity.END; "bot" -> Gravity.START; else -> Gravity.CENTER_HORIZONTAL }
        }
        t.maxWidth = (resources.displayMetrics.widthPixels * 0.72).toInt()
        chatLog.addView(t, params)
        while (chatLog.childCount > 30) chatLog.removeViewAt(0)
        return t
    }

    private fun applyTheme() {
        val c = THEMES[theme].second
        face.theme = theme
        accentViews.forEach { (it.background as? GradientDrawable)?.apply { setColor(c); setStroke(dp(1), c) } }
        themeDots.forEachIndexed { i, v -> (v.background as GradientDrawable).setStroke(dp(3), if (i == theme) 0xFFFFFFFF.toInt() else 0x00000000) }
        picBar.progressTintList = android.content.res.ColorStateList.valueOf(c)
        level.progressTintList = android.content.res.ColorStateList.valueOf(c)
    }

    private fun buildUi(): View {
        val col = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; setPadding(dp(16), dp(20), dp(16), dp(40)) }

        // header + face
        col.addView(text("DeskMascot", 26f, INK, true))
        stateText = text("Not connected", 14f, MUTE).apply {
            val dot = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(0xFF555555.toInt()); setSize(dp(10), dp(10)) }
            setCompoundDrawablesRelativeWithIntrinsicBounds(dot, null, null, null); compoundDrawablePadding = dp(6)
        }
        col.addView(stateText)
        face = FaceView(this)
        col.addView(face, LinearLayout.LayoutParams(dp(240), dp(240)).apply { gravity = Gravity.CENTER_HORIZONTAL; topMargin = dp(14) })
        fun stat(label: String): Pair<View, TextView> {
            val v = text("–", 20f, INK, true).apply { gravity = Gravity.CENTER }
            val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; gravity = Gravity.CENTER; background = round(CARD)
                setPadding(0, dp(10), 0, dp(10)); addView(v); addView(text(label, 13f, MUTE).apply { gravity = Gravity.CENTER }) }
            return box to v
        }
        val (b1, t1) = stat("mood"); val (b2, t2) = stat("room"); val (b3, t3) = stat("its clock")
        sMood = t1; sTemp = t2; sTime = t3
        col.addView(row(b1, b2, b3, top = 14))
        connectBtn = button("Connect", accent = true) { onConnectTap() }
        col.addView(connectBtn, lp(top = 14))

        // chat
        col.addView(heading("Chat with it"))
        val chatCard = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL; background = round(CARD); setPadding(dp(10), dp(10), dp(10), dp(10)) }
        chatLog = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        chatCard.addView(chatLog)
        val passIn = EditText(this).apply { hint = "Passcode (MASCOT_PASS)"; setTextColor(INK); setHintTextColor(MUTE)
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_VARIATION_PASSWORD; background = round(0xFF0F0F12.toInt(), 12); setPadding(dp(12), 0, dp(12), 0) }
        passRow = row(passIn, button("Save") {
            val p = passIn.text.toString().trim(); if (p.isEmpty()) return@button
            prefs.edit().putString("pass", p).apply(); passIn.setText(""); passRow.visibility = View.GONE; bubble("hint", "Passcode saved.")
        })
        passIn.layoutParams = LinearLayout.LayoutParams(0, dp(52), 2f)
        passRow.visibility = if (prefs.getString("pass", "").isNullOrEmpty()) View.VISIBLE else View.GONE
        chatCard.addView(passRow)
        askIn = EditText(this).apply { hint = "Talk to DeskMascot…"; setTextColor(INK); setHintTextColor(MUTE); imeOptions = EditorInfo.IME_ACTION_SEND
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_CAP_SENTENCES; background = round(0xFF0F0F12.toInt(), 12); setPadding(dp(12), 0, dp(12), 0)
            setOnEditorActionListener { _, a, _ -> if (a == EditorInfo.IME_ACTION_SEND) { text.toString().trim().takeIf { it.isNotEmpty() }?.let { ask(it) }; true } else false } }
        val sendBtn = button("Send", accent = true) { askIn.text.toString().trim().takeIf { it.isNotEmpty() }?.let { ask(it) } }
        val askRow = row(askIn, sendBtn)
        askIn.layoutParams = LinearLayout.LayoutParams(0, dp(52), 2f)
        chatCard.addView(askRow)
        chatCard.addView(toggleRow("Read replies out loud", "Uses the phone's voice") { on, _ -> speakOut = on; if (!on) tts?.stop() }.apply {
            background = null; setPadding(dp(4), dp(8), dp(4), 0); (getChildAt(1) as Switch).isChecked = true })
        col.addView(chatCard)
        bubble("hint", "Say hi. Replies show on its screen and set its mood.")

        // sensors
        col.addView(heading("Phone sensors"))
        col.addView(toggleRow("Tilt to look", "Eyes follow your phone") { on, _ -> motion.tilt = on })
        col.addView(toggleRow("Shake for dizzy", "Give the phone a good shake") { on, _ -> motion.shake = on })
        fun micToggle(sw: Switch, on: Boolean, set: (Boolean) -> Unit) {
            if (!on) { set(false); return }
            if (askFor(Manifest.permission.RECORD_AUDIO, sw)) set(true)
        }
        col.addView(toggleRow("Clap to surprise", "A sharp clap or bang") { on, sw -> micToggle(sw, on) { mic.clap = it } })
        col.addView(toggleRow("Talk to it", "Eyes widen while you talk, it chirps back") { on, sw -> micToggle(sw, on) { mic.talk = it } })
        level = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply { max = 100 }
        col.addView(level, lp(top = 4))
        camPreview = PreviewView(this).apply { visibility = View.GONE; scaleType = PreviewView.ScaleType.FILL_CENTER }
        col.addView(toggleRow("Camera: watch me", "Eyes follow your face, it says hi when you come back") { on, sw ->
            if (!on) { faceFollow.stop(); camPreview.visibility = View.GONE; return@toggleRow }
            if (askFor(Manifest.permission.CAMERA, sw)) { camPreview.visibility = View.VISIBLE; faceFollow.start(camPreview) { toast(it) } }
        })
        col.addView(camPreview, lp(h = dp(180), top = 8))

        // moods
        col.addView(heading("Mood"))
        val moods = listOf("Normal", "Happy", "Love", "Surprised", "Dizzy", "Sleepy", "Confused")
        moods.chunked(3).forEachIndexed { r, chunk ->
            col.addView(row(*chunk.mapIndexed { i, n -> button(n) { send("M${r * 3 + i}") } }.toTypedArray(), top = if (r == 0) 0 else 8))
        }
        col.addView(row(button("Pet it") { send("P") }, button("Mute") { muted = !muted; send(if (muted) "Q1" else "Q0") }))
        col.addView(row(button("Show time") { send("D0") }, button("Show date") { send("D1") }))

        // photo
        col.addView(heading("Show a photo"))
        col.addView(button("Choose a photo") { pickPhoto.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly)) })
        crop = CropView(this).apply { visibility = View.GONE }
        col.addView(crop, lp(top = 10))
        cropRow = row(button("Cancel") { crop.bitmap = null; crop.visibility = View.GONE; cropRow.visibility = View.GONE; picNote.text = "Pick a photo, crop it, then send." },
                      button("Send to mascot", accent = true) { sendPhoto() }).apply { visibility = View.GONE }
        col.addView(cropRow)
        picBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply { max = 100 }
        col.addView(picBar, lp(top = 8))
        picNote = text("Pick a photo, crop it, then send. It takes about 5–10 s to appear.", 13f, MUTE)
        col.addView(picNote)
        col.addView(button("Back to eyes") { send("K"); picNote.text = "Back to eyes." }, lp(top = 8))

        // colours
        col.addView(heading("Eye colour"))
        val dots = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        THEMES.forEachIndexed { i, (name, c) ->
            val v = View(this).apply {
                background = GradientDrawable().apply { shape = GradientDrawable.OVAL; setColor(c) }; contentDescription = name
                setOnClickListener { theme = i; prefs.edit().putInt("theme", i).apply(); applyTheme(); send("C$i") }
            }
            themeDots += v
            dots.addView(v, LinearLayout.LayoutParams(0, dp(56), 1f).apply { if (i > 0) marginStart = dp(10) })
        }
        col.addView(dots)
        col.addView(button("Set its clock to my phone's time") { send("T" + localSeconds()) }, lp(top = 22))
        col.addView(text("The clock is also set automatically each time you connect.", 13f, MUTE))

        return ScrollView(this).apply { setBackgroundColor(BG); addView(col); isFillViewport = true }
    }
}
