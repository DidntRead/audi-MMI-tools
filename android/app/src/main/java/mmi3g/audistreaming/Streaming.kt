package mmi3g.audistreaming

/** What the Android Auto mode ([AaService]) and the activity share: the MMI
 * link, the H.264 settings, the night mode and the MMI's deinterlacing
 * ([StreamOptions]). */
object Streaming {
    /** The open link to the MMI, set by the activity. */
    @Volatile var link: AccessoryLink? = null
    /** Frames a second at most, set by the activity (its slider). */
    @Volatile var maxFps = DEFAULT_FPS
    /** H.264 bits a second, set by the activity (its drop-down). */
    @Volatile var bitRate = DEFAULT_BIT_RATE
    /** Hold the screen on while Android Auto runs, set by the activity (its checkbox). */
    @Volatile var keepScreenOn = false
    /** Android Auto's night mode ([NightMode]), set by the activity (its drop-down). */
    @Volatile var nightMode = NightMode.Setting.AUTO
    /** The MMI's deinterlacing of the picture, set by the activity (its drop-down). */
    @Volatile var deint = Deint.WEAVE

    /** In the order of res/values/strings.xml deint_modes; [wire] is the
     * STREAM_SETTINGS value the MMI acts on (`deint=`). */
    enum class Deint(val wire: String) { WEAVE("weave"), ODD_ONLY("odd") }

    const val DEFAULT_FPS = 25
    const val MIN_FPS = 1
    const val MAX_FPS = 25            // the MMI's stream runs at 25
    // H.264 bit rates of the drop-down (res/values/strings.xml bit_rates);
    // 2.5 Mbit/s is ~12 KB a frame at 25 fps
    // at most the MMI's VIDEO_CAPS h264MaxKbit (4 Mbit/s: 6 looked no better)
    val BIT_RATES = intArrayOf(2_500_000, 4_000_000)
    const val DEFAULT_BIT_RATE = 4_000_000
}
