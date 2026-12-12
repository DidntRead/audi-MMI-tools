package mmi3g.audistreaming

import mmi3g.audistreaming.LocationChooser.Source
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class LocationChooserTest {
    private fun fix(atMs: Long, lat: Int = 481234560) = LocationChooser.Fix(lat, -36543210, 5000, 21630, 17358, 106700000, atMs)

    private fun car(fix: Int, atMs: Long, bearing: Int = 106700000) = AccessoryLink.CarFix(
        Proto.CarGps(0, fix, 14, 481234560, -36543210, 5000, 21630, 17358, bearing), atMs)

    @Test
    fun carFirstWhileFresh() {
        val c = fix(10_000, lat = 1)
        val p = fix(10_500, lat = 2)
        assertEquals(Source.CAR, LocationChooser.choose(c, p, 11_000).source)
        assertEquals(c, LocationChooser.choose(c, p, 13_000).fix)
        // the car's fix too old: the phone's
        assertEquals(Source.PHONE, LocationChooser.choose(c, p, 13_001).source)
        assertEquals(p, LocationChooser.choose(c, p, 13_001).fix)
        // no car fix at all
        assertEquals(Source.PHONE, LocationChooser.choose(null, p, 11_000).source)
        // both too old: none
        val none = LocationChooser.choose(c, p, 15_501)
        assertEquals(Source.NONE, none.source)
        assertNull(none.fix)
        assertEquals(Source.NONE, LocationChooser.choose(null, null, 0).source)
    }

    @Test
    fun carFixOnlyWhenValid() {
        assertNull(LocationChooser.fromCar(null))
        assertNull(LocationChooser.fromCar(car(0, 1000)))
        assertNull(LocationChooser.fromCar(car(1, 1000)))
        val f2 = LocationChooser.fromCar(car(2, 1000))!!
        assertEquals(LocationChooser.NONE, f2.altitudeCm)        // 2D: no altitude
        val f3 = LocationChooser.fromCar(car(3, 1000))!!
        assertEquals(LocationChooser.Fix(481234560, -36543210, 5000, 21630, 17358, 106700000, 1000), f3)
        val parked = LocationChooser.fromCar(car(3, 1000, bearing = -1))!!
        assertEquals(LocationChooser.NONE, parked.bearingE6)
    }
}
