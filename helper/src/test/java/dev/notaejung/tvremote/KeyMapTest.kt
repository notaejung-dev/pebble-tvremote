package dev.notaejung.tvremote

import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Test

/** 키 표 자동 검사: 시계 키 번호 1~15가 모두 있고, 신호 바이트가 HID 규격 모양인지 */
class KeyMapTest {

    @Test fun allWatchKeysExist() {
        // 시계 앱 K_CH_UP(1) ~ K_POWER(15)
        for (id in 1..15) assertNotNull("키 $id 없음", KeyMap.of(id))
        assertEquals(15, KeyMap.allIds.size)
    }

    @Test fun reportSizesMatchDescriptor() {
        for (id in KeyMap.allIds) {
            val k = KeyMap.of(id)!!
            val size = if (k.reportId == KeyMap.REPORT_KEYBOARD) 8 else 2
            assertEquals("키 $id 누름 크기", size, k.press.size)
            assertEquals("키 $id 뗌 크기", size, k.release.size)
            assertArrayEquals("키 $id 뗌은 모두 0", ByteArray(size), k.release)
        }
    }

    @Test fun channelAndVolumeUsages() {
        // 소비자 제어 번호는 낮은 바이트 먼저
        assertArrayEquals(byteArrayOf(0x9C.toByte(), 0), KeyMap.of(KeyMap.CH_UP)!!.press)
        assertArrayEquals(byteArrayOf(0x9D.toByte(), 0), KeyMap.of(KeyMap.CH_DOWN)!!.press)
        assertArrayEquals(byteArrayOf(0xE9.toByte(), 0), KeyMap.of(KeyMap.VOL_UP)!!.press)
        assertArrayEquals(byteArrayOf(0xEA.toByte(), 0), KeyMap.of(KeyMap.VOL_DOWN)!!.press)
        assertArrayEquals(byteArrayOf(0x24, 0x02), KeyMap.of(KeyMap.BACK)!!.press)
        // 확인 = 키보드 Enter(0x28), 세 번째 바이트
        assertEquals(0x28.toByte(), KeyMap.of(KeyMap.OK)!!.press[2])
    }

    @Test fun mouseReportShape() {
        // [버튼, 가로, 세로, 스크롤], 범위를 넘으면 ±127로 잘림
        assertArrayEquals(byteArrayOf(1, 5, -3, 0), KeyMap.mouseReport(KeyMap.MOUSE_LEFT, 5, -3, 0))
        assertArrayEquals(byteArrayOf(0, 127, -127, 1), KeyMap.mouseReport(0, 500, -500, 1))
    }

    @Test fun descriptorIsBalanced() {
        // 묶음 시작(0xA1)과 끝(0xC0)이 짝이 맞는지, 보고서 번호 1·2가 들어 있는지
        val d = KeyMap.DESCRIPTOR.map { it.toInt() and 0xFF }
        var i = 0; var depth = 0; val ids = mutableListOf<Int>()
        while (i < d.size) {
            val prefix = d[i]
            val len = when (prefix and 0x03) { 0 -> 0; 1 -> 1; 2 -> 2; else -> 4 }
            if (prefix == 0xA1) depth++
            if (prefix == 0xC0) depth--
            if (prefix == 0x85) ids += d[i + 1]
            i += 1 + len
        }
        assertEquals(d.size, i)
        assertEquals(0, depth)
        assertEquals(listOf(1, 2, 3), ids)
    }
}
