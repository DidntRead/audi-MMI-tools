package mmi3g.audistreaming

import mmi3g.audistreaming.NightMode.Setting
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import java.util.Calendar
import java.util.TimeZone

class NightModeTest {
    private val warsaw = TimeZone.getTimeZone("Europe/Warsaw")

    // Polish wall time -> UTC ms
    private fun at(y: Int, mo: Int, d: Int, h: Int, mi: Int): Long {
        val c = Calendar.getInstance(warsaw)
        c.clear()
        c.set(y, mo - 1, d, h, mi)
        return c.timeInMillis
    }

    private fun minutes(hhmm: String) = hhmm.substring(0, 2).toInt() * 60 + hhmm.substring(3).toInt()

    private fun assertNear(expect: String, utcMs: Long) {
        val got = NightMode.hhmm(utcMs)
        assertTrue("expected ~$expect, got $got", Math.abs(minutes(got) - minutes(expect)) <= 2)
    }

    @Test fun sunTimesMatchTheTable() {
        // central Poland, Polish time (winter and summer time)
        val cases = listOf(
            Triple(at(2027, 1, 1, 12, 0), "07:50", "15:40"),
            Triple(at(2027, 6, 15, 12, 0), "04:21", "21:03"),
            Triple(at(2027, 10, 15, 12, 0), "07:05", "17:50"),
            Triple(at(2027, 11, 1, 12, 0), "06:35", "16:16"),
            Triple(at(2026, 12, 15, 12, 0), "07:43", "15:31"),
        )
        for ((t, rise, set) in cases) {
            val (r, s) = NightMode.sunTimes(t)!!
            assertNear(rise, r)
            assertNear(set, s)
        }
    }

    @Test fun autoSwitchesWithAMargin() {
        // 15 December: sunrise ~07:43, sunset ~15:31
        assertTrue(NightMode.isNight(at(2026, 12, 15, 7, 20), Setting.AUTO))
        assertFalse(NightMode.isNight(at(2026, 12, 15, 7, 35), Setting.AUTO))
        assertFalse(NightMode.isNight(at(2026, 12, 15, 12, 0), Setting.AUTO))
        assertFalse(NightMode.isNight(at(2026, 12, 15, 15, 40), Setting.AUTO))
        assertTrue(NightMode.isNight(at(2026, 12, 15, 15, 50), Setting.AUTO))
        assertTrue(NightMode.isNight(at(2026, 12, 15, 23, 30), Setting.AUTO))
        // just after midnight, still night (the next UTC day's sunrise)
        assertTrue(NightMode.isNight(at(2026, 12, 16, 0, 30), Setting.AUTO))
        assertTrue(NightMode.isNight(at(2026, 12, 16, 2, 0), Setting.AUTO))
        // summer: 21:30 day (sunset ~21:03 + 15), 22:00 night
        assertFalse(NightMode.isNight(at(2027, 6, 15, 21, 10), Setting.AUTO))
        assertTrue(NightMode.isNight(at(2027, 6, 15, 22, 0), Setting.AUTO))
    }

    @Test fun fixedSettings() {
        val noon = at(2026, 12, 15, 12, 0)
        val midnight = at(2026, 12, 15, 23, 59)
        assertFalse(NightMode.isNight(midnight, Setting.DAY))
        assertTrue(NightMode.isNight(noon, Setting.NIGHT))
    }

    @Test fun hhmmIsPolishTime() {
        assertEquals("12:00", NightMode.hhmm(at(2026, 12, 15, 12, 0)))
        assertEquals("21:30", NightMode.hhmm(at(2027, 7, 1, 21, 30)))
    }
}
