// SPDX-FileCopyrightText: 2026 Emre Yıldız
// SPDX-License-Identifier: GPL-3.0-only

package com.eyildizemre.earshot

import java.net.InetAddress
import org.junit.Assert.assertEquals
import org.junit.Test

class BrokerTest {
    // Addresses from the ranges reserved for documentation.
    private fun v4(n: Int) = InetAddress.getByAddress(byteArrayOf(192.toByte(), 0, 2, n.toByte()))

    private fun v6(n: Int) = InetAddress.getByAddress(byteArrayOf(0x20, 0x01, 0x0d, 0xb8.toByte()) + ByteArray(11) + n.toByte())

    @Test
    fun familiesTakeTurnsFromThePreferredOne() {
        assertEquals(listOf(v6(1), v4(1), v6(2), v4(2)), interleaved(listOf(v6(1), v6(2), v4(1), v4(2))))
        assertEquals(listOf(v4(1), v6(1), v4(2), v6(2)), interleaved(listOf(v4(1), v4(2), v6(1), v6(2))))
    }

    @Test
    fun theLongerFamilyEndsTheList() {
        assertEquals(listOf(v6(1), v4(1), v6(2), v6(3)), interleaved(listOf(v6(1), v6(2), v6(3), v4(1))))
    }

    @Test
    fun oneFamilyKeepsItsOrder() {
        assertEquals(listOf(v4(2), v4(1)), interleaved(listOf(v4(2), v4(1))))
    }
}
