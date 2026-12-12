package mmi3g.audistreaming

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Build
import android.os.Bundle
import android.os.Looper

/**
 * The phone's own GPS, the Android Auto mode's backup for the car's
 * ([LocationChooser]): GPS_PROVIDER updates once a second on the given
 * looper while started. Needs ACCESS_FINE_LOCATION (asked by MainActivity);
 * without it [start] returns false and [last] stays null.
 */
class PhoneGps(private val context: Context) : LocationListener {
    @Volatile var last: LocationChooser.Fix? = null
        private set
    var running = false
        private set

    fun allowed(): Boolean = Build.VERSION.SDK_INT < 23 ||
        context.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED

    /** True once updates come (or were already coming). */
    fun start(looper: Looper): Boolean {
        if (running) return true
        if (!allowed()) return false
        val lm = context.getSystemService(Context.LOCATION_SERVICE) as LocationManager
        return try {
            lm.requestLocationUpdates(LocationManager.GPS_PROVIDER, UPDATE_MS, 0f, this, looper)
            running = true
            AppLog.i("AA mode: the phone's GPS on (the backup for the car's)")
            true
        } catch (e: SecurityException) {
            AppLog.w("AA mode: the phone's GPS: no permission", e)
            false
        } catch (e: IllegalArgumentException) {
            AppLog.w("AA mode: the phone has no GPS provider", e)
            false
        }
    }

    fun stop() {
        if (!running) return
        (context.getSystemService(Context.LOCATION_SERVICE) as LocationManager).removeUpdates(this)
        running = false
        last = null
    }

    override fun onLocationChanged(l: Location) {
        last = LocationChooser.Fix(
            (l.latitude * 1e7).toInt(), (l.longitude * 1e7).toInt(),
            if (l.hasAccuracy()) (l.accuracy * 1000).toInt() else 0,
            if (l.hasAltitude()) (l.altitude * 100).toInt() else LocationChooser.NONE,
            if (l.hasSpeed()) (l.speed * 1000).toInt() else LocationChooser.NONE,
            if (l.hasBearing() && l.hasSpeed() && l.speed >= MOVING_M_S) (l.bearing * 1e6).toInt() else LocationChooser.NONE,
            l.elapsedRealtimeNanos / 1_000_000)
    }

    // abstract before API 29: implemented so older phones never miss them
    override fun onProviderEnabled(provider: String) {}
    override fun onProviderDisabled(provider: String) {}
    @Deprecated("Deprecated in Java")
    override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {}

    companion object {
        private const val UPDATE_MS = 1000L
        private const val MOVING_M_S = 0.3f
    }
}
