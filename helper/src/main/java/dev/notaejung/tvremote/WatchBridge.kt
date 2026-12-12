package dev.notaejung.tvremote

import android.content.Context
import android.util.Log
import io.rebble.pebblekit2.client.DefaultPebbleSender
import io.rebble.pebblekit2.common.model.PebbleDictionaryItem
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import java.util.UUID

/**
 * 시계 "TV 리모컨" 앱으로 상태를 보내는 쪽.
 * 키 번호 약속은 watch/package.json 의 messageKeys 와 같음:
 *   CMD=1(시계→폰 1=인사), BTN=2(시계→폰 키 번호), STATUS=3(폰→시계), NAME=4(폰→시계 글)
 */
object WatchBridge {
    val APP_UUID: UUID = UUID.fromString("8d7d504a-568c-41bc-9dae-c800779088da")

    private const val K_STATUS = 3u   // 0=도우미 꺼짐, 1=셋탑 연결됨, 2=셋탑 연결 안 됨, 3=블루투스 문제
    private const val K_NAME = 4u     // 셋탑 이름 또는 짧은 안내

    @Volatile var watchAppOpen = false

    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val lock = Mutex()
    private var sender: DefaultPebbleSender? = null
    private var listening = false
    private var lastSent: Pair<Int, String>? = null

    private fun sender(ctx: Context): DefaultPebbleSender =
        sender ?: DefaultPebbleSender(ctx.applicationContext).also { sender = it }

    // 폰 상태 → 시계 상태 번호와 글
    private fun current(): Pair<Int, String> = when (HidRemote.status) {
        HidRemote.Status.CONNECTED -> 1 to HidRemote.hostName
        HidRemote.Status.WAITING -> 2 to "셋탑 연결 안 됨"
        HidRemote.Status.NOT_READY -> 3 to "폰 블루투스 확인"
        HidRemote.Status.OFF -> 0 to "도우미에서 켜기"
    }

    /** 지금 상태를 시계로 보냄 (force=false 면 바뀌었을 때만) */
    fun sendStatus(ctx: Context, force: Boolean = false, note: String? = null) {
        val (st, name) = current()
        val text = note ?: name
        if (!force && lastSent == st to text) return
        lastSent = st to text
        scope.launch {
            lock.withLock {
                val r = runCatching {
                    sender(ctx).sendDataToPebble(APP_UUID, mapOf(
                        K_STATUS to PebbleDictionaryItem.UInt8(st.toUByte()),
                        K_NAME to PebbleDictionaryItem.Text(text.take(30)),
                    ))
                }.getOrNull()
                Log.i(HidRemote.TAG, "watch status $st/$text -> $r")
            }
        }
    }

    /** 리모컨 상태가 바뀔 때마다 (시계 앱이 열려 있으면) 시계에 알려 줌 */
    fun listenForStatus(ctx: Context) {
        if (listening) return
        listening = true
        val app = ctx.applicationContext
        HidRemote.addListener { if (watchAppOpen) sendStatus(app) }
    }
}
