package mmi3g.audistreaming

import java.util.Calendar
import java.util.Locale
import java.util.TimeZone
import kotlin.math.acos
import kotlin.math.cos
import kotlin.math.sin
import kotlin.math.tan

/**
 * Android Auto's night mode from the clock: night from sunset + [MARGIN_MIN]
 * until sunrise - [MARGIN_MIN], for a fixed place in the middle of Poland
 * (no location permission; Poland's west and east ends are within about
 * 20 minutes of it). Pure: no Android calls, unit-tested.
 *
 * The MMI's own night map follows the car's lights instead
 * (docs/vehicle-data.md §5.2); the phone has no access to those, but it has
 * the right time.
 */
object NightMode {
    /** The drop-down's choices, in the order of res/values/strings.xml night_modes. */
    enum class Setting { AUTO, DAY, NIGHT }

    const val LAT = 52.0
    const val LON = 19.4
    const val MARGIN_MIN = 15
    private const val MIN_MS = 60_000L
    private const val DAY_MS = 86_400_000L
    private val WARSAW: TimeZone = TimeZone.getTimeZone("Europe/Warsaw")

    /** Sunrise and sunset (UTC ms) of the UTC day holding [utcMs]: NOAA's
     * approximation, about a minute off. Null where the sun doesn't rise or set. */
    fun sunTimes(utcMs: Long, lat: Double = LAT, lon: Double = LON): Pair<Long, Long>? {
        val c = Calendar.getInstance(TimeZone.getTimeZone("UTC"))
        c.timeInMillis = utcMs
        val g = 2 * Math.PI / 365 * (c.get(Calendar.DAY_OF_YEAR) - 1)
        val eot = 229.18 * (0.000075 + 0.001868 * cos(g) - 0.032077 * sin(g) -
            0.014615 * cos(2 * g) - 0.040849 * sin(2 * g))
        val decl = 0.006918 - 0.399912 * cos(g) + 0.070257 * sin(g) - 0.006758 * cos(2 * g) +
            0.000907 * sin(2 * g) - 0.002697 * cos(3 * g) + 0.00148 * sin(3 * g)
        val la = Math.toRadians(lat)
        val x = cos(Math.toRadians(90.833)) / (cos(la) * cos(decl)) - tan(la) * tan(decl)
        if (x < -1 || x > 1) return null
        val ha = Math.toDegrees(acos(x))
        val midnight = utcMs - Math.floorMod(utcMs, DAY_MS)
        val rise = midnight + ((720 - 4 * (lon + ha) - eot) * MIN_MS).toLong()
        val set = midnight + ((720 - 4 * (lon - ha) - eot) * MIN_MS).toLong()
        return rise to set
    }

    fun isNight(utcMs: Long, setting: Setting): Boolean = when (setting) {
        Setting.DAY -> false
        Setting.NIGHT -> true
        Setting.AUTO -> {
            val (rise, set) = sunTimes(utcMs) ?: (0L to 0L)
            utcMs < rise - MARGIN_MIN * MIN_MS || utcMs >= set + MARGIN_MIN * MIN_MS
        }
    }

    /** For the log: "sunrise 07:43, sunset 15:31 (Polish time)". */
    fun describe(utcMs: Long): String {
        val (rise, set) = sunTimes(utcMs) ?: return "no sunrise or sunset"
        return "sunrise ${hhmm(rise)}, sunset ${hhmm(set)} (Polish time), switching " +
            "$MARGIN_MIN min after sunset and before sunrise"
    }

    fun hhmm(utcMs: Long): String {
        val c = Calendar.getInstance(WARSAW)
        c.timeInMillis = utcMs
        return String.format(Locale.ROOT, "%02d:%02d", c.get(Calendar.HOUR_OF_DAY), c.get(Calendar.MINUTE))
    }
}
