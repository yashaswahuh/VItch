package com.yashaswahuh.vitch

import com.yashaswahuh.vitch.ui.apps.VItchGuideChapters
import com.yashaswahuh.vitch.ui.apps.searchGuideChapters
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class VItchGuideTest {
    @Test
    fun guideHasTwelveUniqueNonEmptyChapters() {
        assertEquals(12, VItchGuideChapters.size)
        val ids = VItchGuideChapters.map { it.id }.toSet()
        assertEquals(VItchGuideChapters.size, ids.size)
        VItchGuideChapters.forEach { ch ->
            assertTrue("Chapter ${ch.id} should have sections", ch.sections.isNotEmpty())
            assertTrue("Chapter ${ch.id} should have items", ch.sections.all { it.items.isNotEmpty() })
        }
    }

    @Test
    fun searchFindsAppAndModFeaturesAcrossChapters() {
        assertTrue(searchGuideChapters("   ").isEmpty())
        assertTrue(searchGuideChapters("spooner").any { it.chapterIndex == 8 })
        assertTrue(searchGuideChapters("buckme").any { it.chapterIndex == 4 })
        assertTrue(searchGuideChapters("dolly").any { it.chapterIndex == 8 })
        assertTrue(searchGuideChapters("adb").any { it.chapterIndex == 9 })
        assertTrue(searchGuideChapters("boombox").any { it.chapterIndex == 6 })
        assertTrue(searchGuideChapters("000000").any { it.chapterIndex == 10 })
        assertTrue(searchGuideChapters("stutter").any { it.chapterIndex == 11 })
    }
}
