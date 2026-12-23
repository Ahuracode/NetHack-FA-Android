package ir.ahuracode.nethackfa

import android.app.Activity
import android.app.AlertDialog
import android.content.Context
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.ColorDrawable
import android.os.Build
import android.os.Bundle
import android.os.Process
import android.os.VibrationEffect
import android.os.Vibrator
import android.text.Editable
import android.text.InputType
import android.text.SpannableStringBuilder
import android.text.Spanned
import android.text.TextWatcher
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.util.Log
import android.util.TypedValue
import android.view.Gravity
import android.view.KeyEvent
import android.view.View
import android.view.ViewGroup
import android.view.WindowManager
import android.view.inputmethod.EditorInfo
import android.view.inputmethod.InputMethodManager
import android.widget.BaseAdapter
import android.widget.Button
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.HorizontalScrollView
import android.widget.LinearLayout
import android.widget.ListView
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import ir.ahuracode.nethackfa.GameSession.Request
import ir.ahuracode.nethackfa.core.KeyMap
import ir.ahuracode.nethackfa.core.Keys
import ir.ahuracode.nethackfa.core.MapCell
import ir.ahuracode.nethackfa.core.Menus
import ir.ahuracode.nethackfa.core.Modes
import ir.ahuracode.nethackfa.core.NetHackNative
import ir.ahuracode.nethackfa.core.Utf8
import ir.ahuracode.nethackfa.core.YnChoices
import kotlin.concurrent.thread

/**
 * The whole game screen: messages, map, status, a prompt bar for
 * questions, a direction pad and a command bar.  Menus, text windows and
 * text entry are dialogs.  All text except the map is laid out by Android
 * (Persian shaping, Unicode bidi; a paragraph is right-to-left when it has
 * a Persian letter, as in documentation/RTL.md).
 */
class MainActivity : Activity(), GameSession.Listener {
    companion object {
        /** Ends the game process (replaceable in tests). */
        @JvmStatic
        var exitProcess: () -> Unit = { Process.killProcess(Process.myPid()) }
    }

    private lateinit var vazir: Typeface
    private lateinit var vazirBold: Typeface

    private lateinit var mapView: MapView
    private lateinit var msgView: TextView
    private lateinit var statusView: TextView
    private lateinit var promptBar: LinearLayout
    private lateinit var promptText: TextView
    private lateinit var promptButtons: LinearLayout
    private lateinit var dpadBox: View
    private lateinit var keyInput: EditText

    private var dialog: AlertDialog? = null
    private var dialogReq: Request? = null
    private var visible = false
    private var dpadShown = true

    private val prefs by lazy { getSharedPreferences("nethackfa", Context.MODE_PRIVATE) }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        vazir = runCatching { Typeface.createFromAsset(assets, "fonts/Vazirmatn-Regular.ttf") }
            .getOrDefault(Typeface.DEFAULT)
        vazirBold = runCatching { Typeface.createFromAsset(assets, "fonts/Vazirmatn-Bold.ttf") }
            .getOrDefault(Typeface.DEFAULT_BOLD)
        dpadShown = prefs.getBoolean("dpad", true)
        buildUi()
        GameSession.listener = this
        if (!GameSession.started) startGame()
    }

    private fun startGame() {
        msgView.text = getString(R.string.preparing)
        thread(name = "nethack-install") {
            val dir = try {
                DataInstaller.ensure(this)
            } catch (e: Exception) {
                Log.e("nethackfa", "install", e)
                runOnUiThread { fatal(getString(R.string.data_error, e.message ?: e.toString())) }
                return@thread
            }
            try {
                NetHackNative.load()
            } catch (e: Throwable) {
                runOnUiThread { fatal(getString(R.string.native_error, e.message ?: e.toString())) }
                return@thread
            }
            val last = prefs.getString("player", null)
            val args = if (last != null && DataInstaller.hasSave(this, last)) arrayOf("-u", last) else emptyArray()
            runOnUiThread { GameSession.start(dir.absolutePath, args) }
        }
    }

    private fun fatal(msg: String) {
        AlertDialog.Builder(this).setMessage(msg).setCancelable(false)
            .setPositiveButton(R.string.exit) { _, _ -> finishAndRemoveTask() }.show()
    }

    override fun onStart() {
        super.onStart()
        visible = true
        GameSession.listener = this
        GameSession.cancelSave()
        refreshAll()
        if (GameSession.ended) onGameEnded(GameSession.endStatus, GameSession.savedOnExit)
    }

    override fun onStop() {
        super.onStop()
        visible = false
        // the app may be killed in the background: save at the next
        // command prompt (the game then ends; we come back by restoring)
        if (GameSession.started && !GameSession.ended && !isChangingConfigurations) GameSession.requestSave()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        buildUi()
        refreshAll()
    }

    // ---------------------------------------------------------------- UI

    private fun dp(v: Int) = (v * resources.displayMetrics.density).toInt()

    private fun styledText(sizeSp: Float, lines: Int): TextView = TextView(this).apply {
        typeface = vazir
        setTextColor(0xFFE8E8E8.toInt())
        setTextSize(TypedValue.COMPLEX_UNIT_SP, sizeSp)
        textDirection = View.TEXT_DIRECTION_ANY_RTL
        gravity = Gravity.START or Gravity.CENTER_VERTICAL
        setPadding(dp(8), dp(2), dp(8), dp(2))
        if (lines > 0) { minLines = lines; maxLines = lines }
        setLineSpacing(0f, 1.0f)
    }

    private fun cmdButton(label: String, onClick: () -> Unit, help: String? = null): Button =
        Button(this, null, 0, R.style.CmdButton).apply {
            text = label
            typeface = vazir
            isAllCaps = false
            setOnClickListener { onClick() }
            setOnLongClickListener {
                Toast.makeText(this@MainActivity, help ?: label, Toast.LENGTH_SHORT).show(); true
            }
        }

    private fun buildUi() {
        val land = resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        dialogReq = dialogReq // dialogs stay attached to the window

        mapView = MapView(this).apply {
            onTap = { x, y -> mapTapped(x, y, false) }
            onLongPress = { x, y -> mapTapped(x, y, true) }
        }
        msgView = styledText(15f, if (land) 3 else 4).apply {
            setBackgroundColor(0xFF15151C.toInt())
            setOnClickListener { onMessageTap() }
        }
        statusView = styledText(13f, 3).apply { setBackgroundColor(0xFF15151C.toInt()) }

        promptText = styledText(15f, 0).apply { setTextColor(0xFFFFD54F.toInt()) }
        promptButtons = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        promptBar = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            setBackgroundColor(0xFF22222C.toInt())
            addView(promptText)
            addView(HorizontalScrollView(this@MainActivity).apply {
                isHorizontalScrollBarEnabled = false
                addView(promptButtons)
            })
            visibility = View.GONE
        }

        dpadBox = buildDpad()
        dpadBox.visibility = if (dpadShown) View.VISIBLE else View.GONE

        keyInput = EditText(this).apply {
            alpha = 0f
            isCursorVisible = false
            inputType = InputType.TYPE_CLASS_TEXT or InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS or
                InputType.TYPE_TEXT_VARIATION_VISIBLE_PASSWORD
            imeOptions = EditorInfo.IME_ACTION_SEND or EditorInfo.IME_FLAG_NO_EXTRACT_UI
            addTextChangedListener(object : TextWatcher {
                override fun beforeTextChanged(s: CharSequence?, a: Int, b: Int, c: Int) {}
                override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) {
                    if (s == null || count <= 0) return
                    for (i in start until start + count) typed(s[i])
                }
                override fun afterTextChanged(s: Editable?) { if (!s.isNullOrEmpty()) s.clear() }
            })
            setOnEditorActionListener { _, _, _ -> sendKey('\n'.code); true }
            setOnKeyListener { _, code, ev ->
                if (ev.action == KeyEvent.ACTION_DOWN && code == KeyEvent.KEYCODE_DEL) { sendKey(8); true } else false
            }
        }

        val cmds = Commands.bar.map { c -> cmdButton(c.label, { c.keys.forEach { sendKey(it) } }, c.help) }
        val extra = listOf(
            cmdButton(getString(R.string.keyboard), { showKeyboard() }, getString(R.string.help_hint)),
            cmdButton(getString(R.string.dpad), { toggleDpad() }),
            cmdButton("Esc", { sendKey(Keys.ESC) }),
        )

        val root: ViewGroup
        if (!land) {
            val bar = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
            (extra + cmds).forEach { bar.addView(it, LinearLayout.LayoutParams(-2, -2).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) }) }
            root = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                addView(msgView, LinearLayout.LayoutParams(-1, -2))
                addView(mapView, LinearLayout.LayoutParams(-1, 0, 1f))
                addView(statusView, LinearLayout.LayoutParams(-1, -2))
                addView(promptBar, LinearLayout.LayoutParams(-1, -2))
                addView(dpadBox, LinearLayout.LayoutParams(-1, -2))
                addView(HorizontalScrollView(this@MainActivity).apply {
                    isHorizontalScrollBarEnabled = false
                    addView(bar)
                }, LinearLayout.LayoutParams(-1, -2))
                addView(keyInput, LinearLayout.LayoutParams(1, 1))
            }
        } else {
            val grid = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
            (extra + cmds).chunked(3).forEach { row ->
                val r = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
                row.forEach { r.addView(it, LinearLayout.LayoutParams(0, -2, 1f).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) }) }
                grid.addView(r)
            }
            val left = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                addView(msgView, LinearLayout.LayoutParams(-1, -2))
                addView(mapView, LinearLayout.LayoutParams(-1, 0, 1f))
                addView(statusView, LinearLayout.LayoutParams(-1, -2))
            }
            val right = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                addView(promptBar, LinearLayout.LayoutParams(-1, -2))
                addView(dpadBox, LinearLayout.LayoutParams(-1, -2))
                addView(ScrollView(this@MainActivity).apply { addView(grid) }, LinearLayout.LayoutParams(-1, 0, 1f))
                addView(keyInput, LinearLayout.LayoutParams(1, 1))
            }
            root = LinearLayout(this).apply {
                orientation = LinearLayout.HORIZONTAL
                // the map column stays on the left in both UI directions
                layoutDirection = View.LAYOUT_DIRECTION_LTR
                addView(left, LinearLayout.LayoutParams(0, -1, 1f))
                addView(right, LinearLayout.LayoutParams(dp(270), -1))
            }
        }
        root.setBackgroundColor(0xFF101014.toInt())
        root.fitsSystemWindows = true
        setContentView(root)
    }

    private fun buildDpad(): View {
        val grid = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            layoutDirection = View.LAYOUT_DIRECTION_LTR // west stays on the left
        }
        for (row in Commands.dpad) {
            val r = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL; layoutDirection = View.LAYOUT_DIRECTION_LTR }
            for ((label, k) in row) {
                r.addView(cmdButton(label, { sendKey(k.code) }, "$k").apply {
                    setTextSize(TypedValue.COMPLEX_UNIT_SP, 20f)
                    typeface = Typeface.DEFAULT
                }, LinearLayout.LayoutParams(dp(56), dp(44)).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) })
            }
            grid.addView(r)
        }
        val side = LinearLayout(this).apply {
            orientation = LinearLayout.VERTICAL
            addView(cmdButton("<", { sendKey('<'.code) }, "< — بالا رفتن"), LinearLayout.LayoutParams(dp(56), dp(44)).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) })
            addView(cmdButton(">", { sendKey('>'.code) }, "> — پایین رفتن"), LinearLayout.LayoutParams(dp(56), dp(44)).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) })
            addView(cmdButton("Shift", { shiftNext = !shiftNext; toast(if (shiftNext) "دویدن: جهت بعدی با Shift" else "Shift خاموش") }, "حرکت با Shift: دویدن در یک جهت"), LinearLayout.LayoutParams(dp(56), dp(44)).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) })
        }
        return LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER
            layoutDirection = View.LAYOUT_DIRECTION_LTR
            setBackgroundColor(0xFF15151C.toInt())
            addView(grid)
            addView(side)
        }
    }

    private var shiftNext = false

    private fun toast(s: String) = Toast.makeText(this, s, Toast.LENGTH_SHORT).show()

    private fun toggleDpad() {
        dpadShown = !dpadShown
        prefs.edit().putBoolean("dpad", dpadShown).apply()
        dpadBox.visibility = if (dpadShown) View.VISIBLE else View.GONE
    }

    private fun showKeyboard() {
        keyInput.requestFocus()
        val imm = getSystemService(INPUT_METHOD_SERVICE) as InputMethodManager
        imm.showSoftInput(keyInput, InputMethodManager.SHOW_IMPLICIT)
    }

    // ------------------------------------------------------------- input

    /** A key for the game; movement keys get Shift (run) when armed. */
    private fun sendKey(k: Int) {
        var key = k
        if (shiftNext && key in 'a'.code..'z'.code && "hjklyubn".contains(key.toChar())) {
            key = key - 32; shiftNext = false
        }
        when (val p = GameSession.pending) {
            is Request.YesNo -> GameSession.answerYn(key)
            is Request.Key, null -> GameSession.key(key)
            is Request.Menu, is Request.Line, is Request.Text -> {
                if (key == Keys.ESC) closeDialogWithCancel(p)
            }
        }
    }

    /** A character from the soft keyboard. */
    private fun typed(c: Char) {
        val k = KeyMap.commandKey(c) ?: return
        sendKey(k)
    }

    override fun dispatchKeyEvent(event: KeyEvent): Boolean {
        if (event.action != KeyEvent.ACTION_DOWN || dialog?.isShowing == true) return super.dispatchKeyEvent(event)
        if (currentFocus === keyInput && event.keyCode != KeyEvent.KEYCODE_BACK && event.keyCode != KeyEvent.KEYCODE_ESCAPE) {
            return super.dispatchKeyEvent(event)
        }
        val k: Int? = when (event.keyCode) {
            KeyEvent.KEYCODE_ESCAPE -> Keys.ESC
            KeyEvent.KEYCODE_DPAD_LEFT -> 'h'.code
            KeyEvent.KEYCODE_DPAD_RIGHT -> 'l'.code
            KeyEvent.KEYCODE_DPAD_UP -> 'k'.code
            KeyEvent.KEYCODE_DPAD_DOWN -> 'j'.code
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_NUMPAD_ENTER -> '\n'.code
            KeyEvent.KEYCODE_DEL -> 8
            KeyEvent.KEYCODE_BACK -> return super.dispatchKeyEvent(event)
            else -> {
                val u = event.getUnicodeChar(event.metaState and KeyEvent.META_CTRL_MASK.inv())
                when {
                    u == 0 -> null
                    event.isCtrlPressed && u.toChar().isLetter() -> Keys.ctrl(u.toChar())
                    event.isAltPressed && u < 0x80 -> u or 0x80
                    else -> KeyMap.commandKey(u.toChar())
                }
            }
        }
        if (k != null) { sendKey(k); return true }
        return super.dispatchKeyEvent(event)
    }

    @Deprecated("Deprecated in Java")
    override fun onBackPressed() {
        if (GameSession.started && !GameSession.ended) sendKey(Keys.ESC) else super.onBackPressed()
    }

    private fun mapTapped(x: Int, y: Int, long: Boolean) {
        val p = GameSession.pending
        val dirKey = KeyMap.directionTowards(GameSession.curX, GameSession.curY, x, y).code
        when (p) {
            is Request.Key -> when {
                Modes.base(p.mode) == Modes.MORE -> GameSession.key(' '.code)
                Modes.base(p.mode) == Modes.POS -> GameSession.key(Keys.click(x, y, if (long) Keys.CLICK_2 else Keys.CLICK_1))
                else -> GameSession.key(dirKey)
            }
            is Request.YesNo -> if (p.choices.isEmpty() && YnChoices.fromPrompt(p.query).isEmpty()) GameSession.answerYn(dirKey)
            else -> {}
        }
    }

    private fun onMessageTap() {
        val p = GameSession.pending
        if (p is Request.Key && Modes.base(p.mode) == Modes.MORE) { GameSession.key(' '.code); return }
        val hist = GameSession.messageHistory()
        showTextDialog(getString(R.string.message_history), hist.takeLast(200), null)
    }

    // ----------------------------------------------------- game callbacks

    private fun refreshAll() {
        onMapChanged(); onMessagesChanged(); onStatusChanged(); onRequest(GameSession.pending)
    }

    override fun onMapChanged() {
        mapView.setMap(GameSession.map, GameSession.cols, GameSession.rows, GameSession.curX, GameSession.curY)
    }

    override fun onMessagesChanged() {
        val group = GameSession.currentTurnGroup()
        val msgs = GameSession.recentMessages(if (resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE) 3 else 4)
        if (msgs.isEmpty()) return
        val sb = SpannableStringBuilder()
        msgs.forEachIndexed { i, m ->
            if (i > 0) sb.append('\n')
            val start = sb.length
            sb.append(m.text)
            if (m.turnGroup != group) sb.setSpan(ForegroundColorSpan(0xFF8A8A8A.toInt()), start, sb.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
        }
        msgView.text = sb
    }

    override fun onStatusChanged() {
        val lines = GameSession.status
        val sb = SpannableStringBuilder()
        val hp = GameSession.hpPercent
        // the line with the hit points: found by its label, not by its
        // position (blank status lines are dropped)
        val hpLine = lines.indexOfFirst { it.contains("جان:") || it.contains("HP:") }
            .let { if (it >= 0) it else minOf(1, lines.size - 1) }
        lines.forEachIndexed { i, l ->
            if (i > 0) sb.append('\n')
            val start = sb.length
            sb.append(l)
            if (i == hpLine && hp in 0..100) {
                val col = when { hp < 25 -> 0xFFFF5252; hp < 50 -> 0xFFFFB300; else -> 0xFFB9F6CA }.toInt()
                sb.setSpan(ForegroundColorSpan(col), start, sb.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
            }
        }
        statusView.text = sb
    }

    override fun onPlayer(name: String) {
        prefs.edit().putString("player", name).apply()
    }

    override fun onBell() {
        val v = getSystemService(VIBRATOR_SERVICE) as? Vibrator ?: return
        if (Build.VERSION.SDK_INT >= 26) v.vibrate(VibrationEffect.createOneShot(40, 80)) else @Suppress("DEPRECATION") v.vibrate(40)
    }

    override fun onGameEnded(status: Int, saved: Boolean) {
        if (!visible) {
            // saved while in the background: end this process; coming back
            // starts a new one that restores the game
            exitProcess()
            return
        }
        dialog?.dismiss()
        AlertDialog.Builder(this)
            .setTitle(if (saved || status == 0 && GameSession.savedOnExit) R.string.game_saved_title else R.string.game_over_title)
            .setMessage(if (saved) getString(R.string.game_saved_msg) else lastMessages())
            .setCancelable(false)
            .setPositiveButton(if (saved) R.string.continue_game else R.string.new_game) { _, _ -> RestartActivity.restart(this) }
            .setNegativeButton(R.string.exit) { _, _ -> finishAndRemoveTask(); exitProcess() }
            .show().also { styleDialog(it) }
    }

    private fun lastMessages(): String = GameSession.recentMessages(3).joinToString("\n") { it.text }

    override fun onRequest(req: Request?) {
        if (req == null || req !== dialogReq) {
            if (dialogReq != null && req !== dialogReq) { dialog?.dismiss(); dialog = null; dialogReq = null }
        }
        promptBar.visibility = View.GONE
        promptButtons.removeAllViews()
        when (req) {
            null -> {}
            is Request.Key -> showKeyPrompt(req)
            is Request.YesNo -> showYn(req)
            is Request.Line -> if (dialogReq !== req) showLineDialog(req)
            is Request.Menu -> if (dialogReq !== req) showMenu(req)
            is Request.Text -> if (dialogReq !== req) showTextDialog(req.title, req.lines, req)
        }
    }

    private fun promptButton(label: String, key: Int, yn: Boolean) {
        promptButtons.addView(cmdButton(label, { if (yn) GameSession.answerYn(key) else GameSession.key(key) }),
            LinearLayout.LayoutParams(-2, -2).apply { setMargins(dp(2), dp(2), dp(2), dp(2)) })
    }

    private fun showKeyPrompt(req: Request.Key) {
        when {
            Modes.base(req.mode) == Modes.MORE -> {
                promptText.text = ""
                promptButton(getString(R.string.more), ' '.code, false)
                promptBar.visibility = View.VISIBLE
            }
            (req.mode and Modes.DIR) != 0 -> {
                promptText.text = getString(R.string.direction_prompt)
                promptButton("<", '<'.code, false)
                promptButton(">", '>'.code, false)
                promptButton(getString(R.string.esc), Keys.ESC, false)
                promptBar.visibility = View.VISIBLE
                if (!dpadShown) dpadBox.visibility = View.VISIBLE
            }
            Modes.base(req.mode) == Modes.POS && (req.mode and Modes.CMD) == 0 -> {
                // getpos(): pick a map position
                promptText.text = getString(R.string.tap_position)
                promptButton(". انتخاب", '.'.code, false)
                promptButton(", برداشتن", ','.code, false)
                promptButton("; نگاه", ';'.code, false)
                promptButton(getString(R.string.esc), Keys.ESC, false)
                promptBar.visibility = View.VISIBLE
            }
            else -> if (!dpadShown) dpadBox.visibility = View.GONE
        }
    }

    private fun ynLabel(c: Char): String = when (c) {
        'y' -> getString(R.string.yes) + " (y)"
        'n' -> getString(R.string.no) + " (n)"
        'q' -> getString(R.string.quit_choice) + " (q)"
        'a' -> getString(R.string.all) + " (a)"
        else -> c.toString()
    }

    private fun showYn(req: Request.YesNo) {
        promptText.text = req.query
        val choices = req.choices.ifEmpty { YnChoices.fromPrompt(req.query) }.filter { it.code in 33..126 }
        for (c in choices) if (c != '\u001b') promptButton(ynLabel(c), c.code, true)
        if (choices.isEmpty()) {
            // any key: the keyboard, the direction pad or a map tap answers
            promptButton(getString(R.string.keyboard), -1, true).also {
                promptButtons.getChildAt(promptButtons.childCount - 1).setOnClickListener { showKeyboard() }
            }
            if (!dpadShown) dpadBox.visibility = View.VISIBLE
        }
        promptButton(getString(R.string.esc), Keys.ESC, true)
        promptBar.visibility = View.VISIBLE
    }

    // ----------------------------------------------------------- dialogs

    private fun styleDialog(d: AlertDialog) {
        d.window?.setBackgroundDrawable(ColorDrawable(0xFF1C1C24.toInt()))
        for (id in intArrayOf(android.R.id.message, android.R.id.button1, android.R.id.button2, android.R.id.button3)) {
            (d.findViewById<View>(id) as? TextView)?.apply { typeface = vazir; textDirection = View.TEXT_DIRECTION_ANY_RTL }
        }
    }

    private fun titleView(s: String): TextView = styledText(17f, 0).apply {
        text = s
        typeface = vazirBold
        setTextColor(0xFFFFD54F.toInt())
        setPadding(dp(16), dp(12), dp(16), dp(6))
    }

    private fun closeDialogWithCancel(p: Request) {
        dialog?.dismiss(); dialog = null; dialogReq = null
        when (p) {
            is Request.Menu -> GameSession.answerMenu(null)
            is Request.Line -> GameSession.answerLine(null)
            is Request.Text -> GameSession.textDone()
            else -> {}
        }
    }

    private fun showLineDialog(req: Request.Line) {
        val edit = EditText(this).apply {
            typeface = vazir
            setTextColor(Color.WHITE)
            textDirection = View.TEXT_DIRECTION_ANY_RTL
            isSingleLine = true
            imeOptions = EditorInfo.IME_ACTION_DONE
        }
        val box = FrameLayout(this).apply { setPadding(dp(16), 0, dp(16), 0); addView(edit) }
        val d = AlertDialog.Builder(this)
            .setCustomTitle(titleView(req.prompt.ifBlank { getString(R.string.enter_text) }))
            .setView(box)
            .setCancelable(false)
            .setPositiveButton(R.string.ok) { _, _ -> dialogReq = null; GameSession.answerLine(edit.text.toString()) }
            .setNegativeButton(R.string.cancel) { _, _ -> dialogReq = null; GameSession.answerLine(null) }
            .create()
        edit.setOnEditorActionListener { _, _, _ ->
            dialogReq = null; d.dismiss(); GameSession.answerLine(edit.text.toString()); true
        }
        d.setOnKeyListener { _, code, ev ->
            if (ev.action == KeyEvent.ACTION_UP && (code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_ESCAPE)) {
                closeDialogWithCancel(req); true
            } else false
        }
        d.window?.setSoftInputMode(WindowManager.LayoutParams.SOFT_INPUT_STATE_VISIBLE)
        dialog = d; dialogReq = req
        d.show(); styleDialog(d)
        edit.requestFocus()
    }

    private fun showTextDialog(title: String, lines: List<String>, req: Request.Text?) {
        val all = lines.joinToString("\n")
        val tv = styledText(14f, 0).apply {
            text = all
            setTextIsSelectable(true)
            // ASCII art (tombstone, tables) needs a monospace font
            if (!Utf8.hasPersian(all)) { typeface = Typeface.MONOSPACE; textDirection = View.TEXT_DIRECTION_LTR }
            setPadding(dp(16), dp(8), dp(16), dp(8))
        }
        val sv = ScrollView(this).apply { addView(tv) }
        val b = AlertDialog.Builder(this).setView(sv).setCancelable(false)
            .setPositiveButton(R.string.close) { _, _ -> if (req != null) { dialogReq = null; GameSession.textDone() } }
        if (title.isNotBlank()) b.setCustomTitle(titleView(title))
        val d = b.create()
        d.setOnKeyListener { _, code, ev ->
            if (ev.action == KeyEvent.ACTION_UP && (code == KeyEvent.KEYCODE_BACK || code == KeyEvent.KEYCODE_ESCAPE ||
                    code == KeyEvent.KEYCODE_ENTER || code == KeyEvent.KEYCODE_SPACE)) {
                d.dismiss(); if (req != null) { dialogReq = null; GameSession.textDone() }; true
            } else false
        }
        if (req != null) { dialog = d; dialogReq = req }
        d.show(); styleDialog(d)
        if (req == null) sv.post { sv.fullScroll(View.FOCUS_DOWN) }
    }

    private fun showMenu(req: Request.Menu) {
        val n = req.texts.size
        val selected = BooleanArray(n) { (req.flags[it] and Menus.PRESELECTED) != 0 }
        val any = req.how == Menus.PICK_ANY
        lateinit var d: AlertDialog

        fun finish(sel: IntArray?) { dialogReq = null; d.dismiss(); GameSession.answerMenu(sel) }
        fun chosen() = (0 until n).filter { selected[it] }.toIntArray()

        val adapter = object : BaseAdapter() {
            override fun getCount() = n
            override fun getItem(p: Int) = req.texts[p]
            override fun getItemId(p: Int) = p.toLong()
            override fun isEnabled(p: Int) = (req.flags[p] and Menus.SELECTABLE) != 0 && req.how != Menus.PICK_NONE
            override fun getView(p: Int, convert: View?, parent: ViewGroup?): View {
                val tv = (convert as? TextView) ?: styledText(15f, 0).apply { setPadding(dp(14), dp(7), dp(14), dp(7)) }
                val f = req.flags[p]
                val sb = SpannableStringBuilder()
                val selectable = (f and Menus.SELECTABLE) != 0
                if (selectable && any) sb.append(if (selected[p]) "☑ " else "☐ ")
                if (req.accels[p] != 0) {
                    val s = sb.length
                    sb.append("\u2066").append(req.accels[p].toChar()).append(" -\u2069 ")
                    sb.setSpan(ForegroundColorSpan(0xFFFFB300.toInt()), s, sb.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                }
                val g = req.glyphs[p]
                if (g != 0) {
                    val s = sb.length
                    sb.append("\u2066").append(MapCell.text(g)).append("\u2069 ")
                    sb.setSpan(ForegroundColorSpan(MapCell.PALETTE[MapCell.color(g)]), s, sb.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                }
                val s = sb.length
                sb.append(req.texts[p])
                if (Menus.hasColor(f)) sb.setSpan(ForegroundColorSpan(MapCell.PALETTE[Menus.color(f)]), s, sb.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                if ((f and Menus.HEADING) != 0) sb.setSpan(StyleSpan(Typeface.BOLD), s, sb.length, Spanned.SPAN_EXCLUSIVE_EXCLUSIVE)
                tv.text = sb
                tv.setBackgroundColor(
                    when {
                        selected[p] && selectable -> 0xFF3A3320.toInt()
                        (f and Menus.HEADING) != 0 -> 0xFF262630.toInt()
                        else -> Color.TRANSPARENT
                    },
                )
                tv.setTextColor(if (selectable || (f and Menus.HEADING) != 0) 0xFFE8E8E8.toInt() else 0xFFB0B0B0.toInt())
                return tv
            }
        }
        val list = ListView(this).apply {
            this.adapter = adapter
            divider = ColorDrawable(0xFF2A2A34.toInt()); dividerHeight = 1
            setOnItemClickListener { _, _, p, _ ->
                if (any) { selected[p] = !selected[p]; adapter.notifyDataSetChanged() } else finish(intArrayOf(p))
            }
        }
        val b = AlertDialog.Builder(this).setView(list).setCancelable(false)
        if (req.prompt.isNotBlank()) b.setCustomTitle(titleView(req.prompt))
        when (req.how) {
            Menus.PICK_NONE -> b.setPositiveButton(R.string.close) { _, _ -> finish(IntArray(0)) }
            Menus.PICK_ONE -> {
                if (selected.any { it }) b.setPositiveButton(R.string.ok) { _, _ -> finish(chosen()) }
                b.setNegativeButton(R.string.cancel) { _, _ -> finish(null) }
            }
            else -> {
                b.setPositiveButton(R.string.ok) { _, _ -> finish(chosen()) }
                b.setNegativeButton(R.string.cancel) { _, _ -> finish(null) }
                b.setNeutralButton(R.string.all, null)
            }
        }
        d = b.create()
        d.setOnKeyListener { _, code, ev ->
            if (ev.action != KeyEvent.ACTION_DOWN) return@setOnKeyListener false
            when (code) {
                KeyEvent.KEYCODE_BACK, KeyEvent.KEYCODE_ESCAPE -> { finish(null); true }
                KeyEvent.KEYCODE_ENTER -> { finish(if (req.how == Menus.PICK_NONE) IntArray(0) else chosen()); true }
                else -> {
                    val u = ev.getUnicodeChar(ev.metaState)
                    val k = if (u != 0) KeyMap.commandKey(u.toChar()) else null
                    val idx = if (k != null) req.accels.indexOf(k) else -1
                    if (idx >= 0 && (req.flags[idx] and Menus.SELECTABLE) != 0) {
                        if (any) { selected[idx] = !selected[idx]; adapter.notifyDataSetChanged() } else finish(intArrayOf(idx))
                        true
                    } else false
                }
            }
        }
        dialog = d; dialogReq = req
        d.show(); styleDialog(d)
        if (any) d.getButton(AlertDialog.BUTTON_NEUTRAL)?.setOnClickListener {
            val all = (0 until n).filter { (req.flags[it] and Menus.SELECTABLE) != 0 }
            val to = !all.all { selected[it] }
            all.forEach { selected[it] = to }
            adapter.notifyDataSetChanged()
        }
    }
}
