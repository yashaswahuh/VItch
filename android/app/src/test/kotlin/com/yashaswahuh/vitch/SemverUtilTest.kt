package com.yashaswahuh.vitch

import com.yashaswahuh.vitch.data.SemverUtil
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class SemverUtilTest {
    @Test
    fun comparesVersionsCorrectly() {
        assertTrue(SemverUtil.compare("v0.5.1", "0.5.0") > 0)
        assertTrue(SemverUtil.compare("1.0.0", "0.9.9") > 0)
        assertEquals(0, SemverUtil.compare("v0.5.0", "0.5.0"))
        assertTrue(SemverUtil.compare("0.4.6", "0.5.0") < 0)
    }
}
