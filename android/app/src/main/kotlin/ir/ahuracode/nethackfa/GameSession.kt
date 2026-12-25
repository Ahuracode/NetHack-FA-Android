package ir.ahuracode.nethackfa

import android.os.Handler
import android.os.Looper
import android.util.Log
import ir.ahuracode.nethackfa.core.Keys
import ir.ahuracode.nethackfa.core.Modes
import ir.ahuracode.nethackfa.core.NativeUi
import ir.ahuracode.nethackfa.core.NetHackNative
import ir.ahuracode.nethackfa.core.Utf8
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.atomic.AtomicBoolean

/**
 * The running game, for the life of the process (the native core runs one
 * game per process).  Implements [NativeUi] on the game thread; keeps the
 * latest screen state so a (re)attached activity can draw it, and hands
 * blocking requests to the activity as [Request]s.  Answers come back
 * through [answer] / [key].
 */
object GameSession : NativeUi {
    private const val TAG = "nethackfa"

    sealed class Request {
        /**
         * Set by the first answer to this request.  A dialog or prompt
         * button answers once: a double tap must not leave a second answer
         * in the queue for the next question (a stray 'y' would then be a
         * move to the north-west, a stray menu pick would choose in the
         * next menu).
         */
        internal val answered = AtomicBoolean(false)

        /** Claims the right to answer; false when already answered. */
        fun claim(): Boolean = answered.compareAndSet(false, true)

        class Key(val mode: Int, val prompt: String = "") : Request()
        class YesNo(val query: String, val choices: String, val def: Int) : Request()
        class Line(val prompt: String) : Request()
        class Menu(
            val prompt: String, val how: Int, val texts: List<String>,
            val accels: IntArray, val flags: IntArray, val glyphs: IntArray,
        ) : Request()
        class Text(val title: String, val lines: List<String>) : Request()
    }

    data class Message(val text: String, val attr: Int, val turnGroup: Int)

    interface Listener {
        fun onMapChanged()
        fun onMessagesChanged()
        fun onStatusChanged()
        fun onRequest(req: Request?)
        fun onPlayer(name: String)
        fun onGameEnded(status: Int, saved: Boolean)
        fun onBell()
    }

    private sealed class Answer {
        data class K(val key: Int) : Answer()
        data class Yn(val c: Int) : Answer()
        data class Ln(val text: String?) : Answer()
        class Mn(val sel: IntArray?) : Answer()
        object TextDone : Answer()
        object Wake : Answer()
    }

    private val main = Handler(Looper.getMainLooper())
    private val answers = LinkedBlockingQueue<Answer>()

    @Volatile var listener: Listener? = null
    @Volatile var started = false; private set
    @Volatile var ended = false; private set
    @Volatile var endStatus = 0; private set
    @Volatile var savedOnExit = false; private set

    // screen state (written on the game thread, read on the UI thread)
    @Volatile var map: IntArray = IntArray(0); private set
    @Volatile var cols = 80; private set
    @Volatile var rows = 21; private set
    @Volatile var curX = 0; private set
    @Volatile var curY = 0; private set
    @Volatile var status: List<String> = emptyList(); private set
    @Volatile var hpPercent = -1; private set
    @Volatile var pending: Request? = null; private set
    @Volatile var playerName: String? = null; private set
    private val messages = ArrayList<Message>()
    private val history = ArrayList<String>()
    private var turnGroup = 0

    /**
     * Input tracing for tests on a device or emulator, off by default:
     * adb shell setprop log.tag.nethackfa DEBUG
     */
    private fun trace(msg: String) { if (Log.isLoggable(TAG, Log.DEBUG)) Log.d(TAG, msg) }

    @Volatile private var saveRequested = false
    @Volatile private var saving = false

    fun recentMessages(max: Int): List<Message> = synchronized(messages) { messages.takeLast(max) }
    fun currentTurnGroup(): Int = synchronized(messages) { turnGroup }
    fun messageHistory(): List<String> = synchronized(messages) { ArrayList(history) }

    /** Starts the game thread once per process. */
    fun start(dataDir: String, args: Array<String>) {
        if (started) return
        started = true
        Thread(null, {
            val st = try {
                NetHackNative.run(dataDir, this, args)
            } catch (t: Throwable) {
                Log.e(TAG, "game crashed", t); -1
            }
            endStatus = st
            ended = true
            savedOnExit = saving
            pending = null
            main.post { listener?.onGameEnded(st, savedOnExit) }
        }, "nethack", 16L * 1024 * 1024).start()
    }

    // ---- input from the UI ---------------------------------------------

    /** A key typed ahead or for the current key wait (direction pad, keyboard, map). */
    fun key(k: Int) { answers.offer(Answer.K(k)) }

    /** The one answer to [req] (a prompt button): ignored when it was answered already. */
    fun keyFor(req: Request, k: Int) { if (req.claim()) answers.offer(Answer.K(k)) }
    fun answerYn(req: Request, c: Int) { if (req.claim()) answers.offer(Answer.Yn(c)) }
    fun answerLine(req: Request, s: String?) { if (req.claim()) answers.offer(Answer.Ln(s)) }
    fun answerMenu(req: Request, sel: IntArray?) { if (req.claim()) answers.offer(Answer.Mn(sel)) }
    fun textDone(req: Request) { if (req.claim()) answers.offer(Answer.TextDone) }

    /** The app goes to the background: save at the next command prompt. */
    fun requestSave() {
        saveRequested = true
        answers.offer(Answer.Wake)
    }

    fun cancelSave() { saveRequested = false }

    // ---- NativeUi (game thread) ----------------------------------------

    private fun post(r: Runnable) = main.post(r)

    private fun setPending(r: Request?) {
        pending = r
        post { listener?.onRequest(r) }
    }

    override fun onMap(cells: IntArray, cols: Int, rows: Int, curX: Int, curY: Int) {
        if (curX != this.curX || curY != this.curY) trace("cursor $curX,$curY")
        this.map = cells; this.cols = cols; this.rows = rows; this.curX = curX; this.curY = curY
        post { listener?.onMapChanged() }
    }

    override fun onMessage(msg: ByteArray, attr: Int) {
        val s = Utf8.decode(msg)
        synchronized(messages) {
            messages.add(Message(s, attr, turnGroup))
            if (messages.size > 300) messages.subList(0, 100).clear()
            history.add(s)
            if (history.size > 1000) history.subList(0, 200).clear()
        }
        post { listener?.onMessagesChanged() }
    }

    override fun onClearMessages() {
        synchronized(messages) { turnGroup++ }
        post { listener?.onMessagesChanged() }
    }

    override fun onStatus(lines: Array<ByteArray>, hpPercent: Int) {
        status = lines.map { Utf8.decode(it) }.filter { it.isNotBlank() }
        this.hpPercent = hpPercent
        post { listener?.onStatusChanged() }
    }

    override fun waitKey(mode: Int, prompt: ByteArray?): Int {
        if ((mode and Modes.CMD) != 0 && saveRequested) {
            saveRequested = false; saving = true
            return Keys.SAVE
        }
        setPending(Request.Key(mode, Utf8.decode(prompt)))
        try {
            while (true) {
                when (val a = answers.take()) {
                    is Answer.K -> { trace("key ${a.key} mode=$mode"); return a.key }
                    is Answer.Yn -> { trace("key ${a.c} mode=$mode"); return a.c }
                    is Answer.Wake -> if ((mode and Modes.CMD) != 0 && saveRequested) {
                        saveRequested = false; saving = true
                        return Keys.SAVE
                    }
                    else -> {} // stale answer for an earlier dialog
                }
            }
        } finally {
            pending = null; post { if (pending == null) listener?.onRequest(null) }
        }
    }

    override fun yesNo(query: ByteArray, choices: ByteArray?, def: Int): Int {
        setPending(Request.YesNo(Utf8.decode(query), Utf8.decode(choices), def))
        try {
            while (true) {
                when (val a = answers.take()) {
                    is Answer.Yn -> return a.c
                    is Answer.K -> return a.key
                    else -> {}
                }
            }
        } finally {
            pending = null; post { listener?.onRequest(null) }
        }
    }

    override fun getLine(prompt: ByteArray): ByteArray? {
        setPending(Request.Line(Utf8.decode(prompt)))
        try {
            while (true) {
                when (val a = answers.take()) {
                    is Answer.Ln -> return a.text?.let { Utf8.encode(it) }
                    else -> {}
                }
            }
        } finally {
            pending = null; post { listener?.onRequest(null) }
        }
    }

    override fun selectMenu(
        prompt: ByteArray?, how: Int, texts: Array<ByteArray>,
        accels: IntArray, flags: IntArray, glyphs: IntArray,
    ): IntArray? {
        setPending(Request.Menu(Utf8.decode(prompt), how, texts.map { Utf8.decode(it) }, accels, flags, glyphs))
        try {
            while (true) {
                when (val a = answers.take()) {
                    is Answer.Mn -> return a.sel
                    else -> {}
                }
            }
        } finally {
            pending = null; post { listener?.onRequest(null) }
        }
    }

    override fun showText(title: ByteArray?, lines: Array<ByteArray>, blocking: Boolean) {
        val req = Request.Text(Utf8.decode(title), lines.map { Utf8.decode(it) })
        if (saving) return
        setPending(req)
        try {
            while (true) {
                if (answers.take() is Answer.TextDone) return
            }
        } finally {
            pending = null; post { listener?.onRequest(null) }
        }
    }

    override fun rawPrint(msg: ByteArray) {
        val s = Utf8.decode(msg)
        Log.i(TAG, "raw: $s")
        if (s.isNotBlank()) onMessage(msg, 0)
    }

    override fun onPlayer(name: ByteArray) {
        val n = Utf8.decode(name)
        playerName = n
        post { listener?.onPlayer(n) }
    }

    override fun bell() { post { listener?.onBell() } }
}
