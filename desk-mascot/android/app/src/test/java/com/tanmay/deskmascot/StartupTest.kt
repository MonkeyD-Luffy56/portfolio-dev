package com.tanmay.deskmascot

import android.widget.Button
import org.junit.Assert.assertNotNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34])
class StartupTest {
    @Test fun appOpensAndButtonsWork() {
        val a = Robolectric.buildActivity(MainActivity::class.java).setup().get()
        assertNotNull(a.window.decorView)
        // tap every button that doesn't need hardware: moods, pet, colours, show time etc.
        fun walk(v: android.view.View) {
            if (v is Button && v.text.toString() !in setOf("Connect", "Choose a photo")) v.performClick()
            if (v is android.view.ViewGroup) for (i in 0 until v.childCount) walk(v.getChildAt(i))
        }
        walk(a.window.decorView)
        val c = CropView(a); c.layout(0, 0, 600, 600)
        c.bitmap = android.graphics.Bitmap.createBitmap(400, 300, android.graphics.Bitmap.Config.ARGB_8888)
        assert(c.crop565()!!.size == 120 * 120 * 2)
    }
}
