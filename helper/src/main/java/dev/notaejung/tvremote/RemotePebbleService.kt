package dev.notaejung.tvremote

import io.rebble.pebblekit2.client.BasePebbleListenerService
import io.rebble.pebblekit2.common.model.PebbleDictionary
import io.rebble.pebblekit2.common.model.ReceiveResult
import io.rebble.pebblekit2.common.model.WatchIdentifier
import java.util.UUID

/**
 * 시계 "TV 리모컨" 앱에서 오는 메시지를 받는 서비스.
 *  - CMD 1(인사): 시계 앱이 막 열림 → 지금 상태를 보내 줌
 *  - BTN n: 버튼을 누름 → 셋탑에 키 n 보냄 (실패하면 이유를 시계에 알림)
 *  - MOUSE: 터치 마우스 이동·클릭·스크롤 → 블루투스 마우스 신호로 보냄
 */
class RemotePebbleService : BasePebbleListenerService() {

    // 숫자 값 꺼내기 (시계가 보낸 크기에 상관없이)
    private fun num(data: PebbleDictionary, key: UInt): Int? =
        (data[key]?.value as? Number)?.toInt()
            ?: data[key]?.value?.toString()?.toIntOrNull()

    // 바이트 값 꺼내기
    @OptIn(ExperimentalUnsignedTypes::class)
    private fun bytes(data: PebbleDictionary, key: UInt): ByteArray? = when (val v = data[key]?.value) {
        is ByteArray -> v
        is UByteArray -> v.asByteArray()
        else -> null
    }

    override suspend fun onMessageReceived(
        watchappUUID: UUID,
        data: PebbleDictionary,
        watch: WatchIdentifier,
    ): ReceiveResult {
        if (watchappUUID != WatchBridge.APP_UUID) return ReceiveResult.Nack
        WatchBridge.watchAppOpen = true
        val ctx = applicationContext

        // 리모컨 서비스가 꺼져 있으면 켜 보기 (안드로이드가 막으면 시계에 "도우미에서 켜기" 표시)
        if (!RemoteService.running) runCatching { RemoteService.start(ctx) }
        WatchBridge.listenForStatus(ctx)

        if (num(data, 1u) == 1) WatchBridge.sendStatus(ctx, force = true)   // 인사

        // MOUSE(5): 4바이트 [가로 이동, 세로 이동, 클릭, 스크롤] (부호 있는 바이트)
        bytes(data, 5u)?.takeIf { it.size >= 4 }?.let { b ->
            HidRemote.mouse(b[0].toInt(), b[1].toInt(), b[2].toInt(), b[3].toInt())
        }

        num(data, 2u)?.let { id ->
            HidRemote.press(id) { ok, msg ->
                if (!ok) WatchBridge.sendStatus(ctx, force = true, note = msg)   // 실패 이유 표시
                else WatchBridge.sendStatus(ctx)                                  // 상태가 바뀌었으면만
            }
        }
        return ReceiveResult.Ack
    }

    override fun onAppOpened(watchappUUID: UUID, watch: WatchIdentifier) {
        if (watchappUUID == WatchBridge.APP_UUID) WatchBridge.watchAppOpen = true
    }

    override fun onAppClosed(watchappUUID: UUID, watch: WatchIdentifier) {
        if (watchappUUID == WatchBridge.APP_UUID) WatchBridge.watchAppOpen = false
    }
}
