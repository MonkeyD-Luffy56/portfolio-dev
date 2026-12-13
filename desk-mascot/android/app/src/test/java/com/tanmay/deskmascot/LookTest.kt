package com.tanmay.deskmascot

import android.graphics.Bitmap
import android.graphics.Canvas
import android.view.View
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.Robolectric
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode
import java.io.FileOutputStream

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [34], qualifiers = "w400dp-h2600dp-xhdpi")
@GraphicsMode(GraphicsMode.Mode.NATIVE)
class LookTest {
    @Test fun screenshot() {
        val a = Robolectric.buildActivity(MainActivity::class.java).setup().get()
        val root = a.window.decorView.rootView
        root.measure(View.MeasureSpec.makeMeasureSpec(800, View.MeasureSpec.EXACTLY), View.MeasureSpec.makeMeasureSpec(5200, View.MeasureSpec.EXACTLY))
        root.layout(0, 0, 800, 5200)
        val b = Bitmap.createBitmap(800, 5200, Bitmap.Config.ARGB_8888)
        root.draw(Canvas(b))
        FileOutputStream("/tmp/app_shot.png").use { b.compress(Bitmap.CompressFormat.PNG, 100, it) }
    }
}
