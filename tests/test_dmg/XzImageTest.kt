// PC test of LZMA-packed disk images (android-app/.../DmgImage.kt): the images tests/test_dmg/udif_images.py wrote,
// good ones against the bytes they were made from, damaged ones refused with a DmgFormatException and no wrong bytes.
//
// Argument: <folder with the images>

import com.K1rAQu.Machlator.DmgFormatException
import com.K1rAQu.Machlator.DmgImage
import java.io.File
import kotlin.system.exitProcess

fun main(args: Array<String>) {
    val dir = File(args[0])
    var failures = 0
    fun check(what: String, ok: Boolean, detail: String = "") {
        if (!ok) failures++
        println("${if (ok) "ok  " else "FAIL"}  $what${if (detail.isNotEmpty()) "  ($detail)" else ""}")
    }
    for (name in listOf("mixed", "no_crc")) {
        val want = File(dir, "$name.raw").readBytes()
        DmgImage(File(dir, "$name.dmg")).use { dmg ->
            val part = dmg.mainPartition()
            val whole = ByteArray(want.size)
            dmg.read(part, 0, whole, 0, whole.size)
            check("$name: ${part.chunks.size} chunks, ${want.size} bytes, all equal", whole.contentEquals(want))
            check("$name: checksum", dmg.verifyChecksum(part) == if (name == "mixed") true else null)
            // Reads that start and end anywhere, back and forth between chunks.
            val rnd = java.util.Random(7)
            var wrong = 0
            repeat(300) {
                val at = rnd.nextInt(want.size)
                val n = minOf(want.size - at, 1 + rnd.nextInt(if (it % 50 == 0) 5_000_000 else 70_000))
                val b = ByteArray(n)
                dmg.read(part, at.toLong(), b, 0, n)
                if (!b.contentEquals(want.copyOfRange(at, at + n))) wrong++
            }
            check("$name: 300 reads at random places", wrong == 0, "$wrong differ")
        }
    }
    DmgImage(File(dir, "crc_wrong.dmg")).use { check("a wrong checksum is told", it.verifyChecksum(it.mainPartition()) == false) }
    for (f in dir.listFiles().orEmpty().filter { it.name.startsWith("bad_") }.sorted()) {
        val r = runCatching { DmgImage(f).use { it.read(it.mainPartition(), 0, ByteArray(1 shl 20), 0, 1 shl 20) } }
        val e = r.exceptionOrNull()
        check("${f.name} is refused", e is DmgFormatException, e?.toString() ?: "it was read")
    }
    println(if (failures == 0) "LZMA images: all passed" else "LZMA images: $failures FAILED")
    if (failures != 0) exitProcess(1)
}