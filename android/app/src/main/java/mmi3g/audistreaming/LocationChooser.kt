package mmi3g.audistreaming

/**
 * Which position Android Auto gets in the Android Auto mode: the car's GPS
 * (from the MMI, on its VIDEO_ACKS) while it has a valid, fresh fix, else
 * the phone's own GPS while that is fresh, else none. Pure: the caller gives
 * both sources and the time ([android.os.SystemClock.elapsedRealtime]).
 *
 * The car's fix is the raw receiver position (no dead reckoning), once a
 * second, and only while the MMI streams (no VIDEO_ACKS without frames).
 */
object LocationChooser {
    /** A car fix older than this is not used (the MMI sends one a second). */
    const val CAR_FRESH_MS = 3_000L
    /** Nor a phone fix older than this. */
    const val PHONE_FRESH_MS = 5_000L

    enum class Source { CAR, PHONE, NONE }

    /** One position in Android Auto's LocationData units; [NONE]: left out.
     * [atMs]: when it was measured, on the elapsedRealtime clock. */
    data class Fix(val latE7: Int, val lonE7: Int, val accuracyMm: Int, val altitudeCm: Int,
                   val speedMmS: Int, val bearingE6: Int, val atMs: Long)

    data class Choice(val source: Source, val fix: Fix?)

    const val NONE = Int.MIN_VALUE

    /** The car's fix as a [Fix]; null when the car has no usable fix. */
    fun fromCar(c: AccessoryLink.CarFix?): Fix? {
        val g = c?.gps ?: return null
        if (!g.valid) return null
        return Fix(g.latE7, g.lonE7, g.accuracyMm, if (g.fix >= 3) g.altitudeCm else NONE, g.speedMmS,
            if (g.hasBearing) g.bearingE6 else NONE, c.atMs)
    }

    fun choose(car: Fix?, phone: Fix?, nowMs: Long): Choice = when {
        car != null && nowMs - car.atMs <= CAR_FRESH_MS -> Choice(Source.CAR, car)
        phone != null && nowMs - phone.atMs <= PHONE_FRESH_MS -> Choice(Source.PHONE, phone)
        else -> Choice(Source.NONE, null)
    }
}
