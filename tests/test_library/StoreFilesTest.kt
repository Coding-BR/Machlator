// PC test of how the store downloader (android-app/.../StoreDownload.kt) lays files on a disk, with a made-up store and
// no network: files grow with their data and are never given their full length ahead of it (a USB drive would fill it
// with zeros), a pause is honoured before the first chunk, a paused download goes on where it was, and data that is
// gone is downloaded again. Run by tests/test_library/run_store_files_test.py <empty folder>.

import com.K1rAQu.Machlator.StoreDownload
import java.io.File
import java.io.RandomAccessFile
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong

private const val CHUNK = 64 * 1024
private var failures = 0
private fun check(what: String, ok: Boolean, detail: Any? = null) {
    println((if (ok) "ok    " else "FAIL  ") + what + (detail?.let { "  ($it)" } ?: ""))
    if (!ok) failures++
}

private fun data(file: Int, chunk: Int, size: Int) = ByteArray(size).also { java.util.Random(file * 100_003L + chunk).nextBytes(it) }
private fun sha(vararg parts: ByteArray) = MessageDigest.getInstance("SHA-1").let { m -> parts.forEach { m.update(it) }; m.digest() }

private class Shop : StoreDownload.Source {
    override val hashAlgorithm = "SHA-1"
    override val servers = 4
    val fetched = AtomicInteger()
    /** The first asking of this (file, chunk) fails: it comes later than the ones behind it. */
    var late: Pair<Int, Int>? = null
    var onFetch: () -> Unit = {}
    override fun serverName(server: Int) = "server $server"
    override fun fetch(item: StoreDownload.Item, chunk: StoreDownload.Chunk, server: Int, dest: ByteArray): Int {
        @Suppress("UNCHECKED_CAST") val at = chunk.ref as Pair<Int, Int>
        onFetch()
        if (at == late) { late = null; throw java.net.SocketTimeoutException("late on purpose") }
        data(at.first, at.second, chunk.size).copyInto(dest)
        fetched.incrementAndGet()
        return chunk.size
    }
}

private fun plan(work: File): StoreDownload.Plan {
    val sizes = listOf(40 * CHUNK + 1234, 0, 5, 60 * CHUNK, CHUNK)
    val files = sizes.mapIndexed { fi, size ->
        val parts = (0 until (size + CHUNK - 1) / CHUNK).map { data(fi, it, minOf(CHUNK, size - it * CHUNK)) }
        StoreDownload.Item("d$fi/f$fi.bin", size.toLong(), if (size == 0) ByteArray(0) else sha(*parts.toTypedArray()), "g",
            parts.mapIndexed { ci, b -> StoreDownload.Chunk(sha(b), ci.toLong() * CHUNK, b.size, fi to ci) }, false)
    }
    return StoreDownload.layOut("Test", File(work, "game"), File(work, "journal"), files, listOf("empty"), emptyList(), emptyList(), "v1")
}

private fun complete(p: StoreDownload.Plan) = p.files.all { f ->
    File(p.dest, f.path).let { it.isFile && it.length() == f.size && (f.size == 0L || sha(it.readBytes()).contentEquals(f.hash)) }
}

fun main(args: Array<String>) {
    val root = File(args[0])
    val quiet = { _: Long, _: Long, _: Int -> }

    // A pause asked before the first chunk: nothing is fetched, no file takes room.
    run {
        val p = plan(File(root, "a")); val shop = Shop()
        val out = StoreDownload(shop).run(p, 8, quiet, { true })
        check("a pause at 0% is honoured", out == StoreDownload.Outcome.PAUSED && shop.fetched.get() == 0, out)
        check("... and no file was made at its full length", p.files.none { File(p.dest, it.path).length() > 0 })
    }

    val work = File(root, "b")
    val p = plan(work)
    val chunks = p.files.sumOf { it.chunks.size }
    // Stopped in the middle: files hold their data and little more.
    val shop = Shop()
    var stop = false
    val most = AtomicLong()
    shop.onFetch = {
        val onDisk = p.files.sumOf { File(p.dest, it.path).length() }
        val got = (shop.fetched.get() + 1L) * CHUNK
        most.accumulateAndGet(onDisk - got) { a, b -> maxOf(a, b) }
        if (shop.fetched.get() >= 30) stop = true
    }
    val first = StoreDownload(shop).run(p, 8, quiet, { stop })
    val kept = StoreDownload(shop).readJournal(p).chunks.size
    check("the download pauses in the middle", first == StoreDownload.Outcome.PAUSED && kept in 1 until chunks, "$kept of $chunks")
    check("files are not longer than what was fetched, but for the chunks under way", most.get() <= 8L * CHUNK, "${most.get() / CHUNK} chunks ahead")
    check("an unfinished file is shorter than it will be", p.files.any { f -> File(p.dest, f.path).let { it.isFile && it.length() < f.size } })

    // Continued, a chunk coming late: only what is missing is fetched, everything matches.
    val shop2 = Shop().apply { late = 3 to 20 }
    check("it goes on to the end", StoreDownload(shop2).run(p, 8, quiet, { false }) == StoreDownload.Outcome.DONE && shop2.late == null)
    check("only the missing chunks were fetched", shop2.fetched.get() == chunks - kept, "${shop2.fetched.get()} of ${chunks - kept}")
    check("every file matches", complete(p))
    check("the empty file and folder are there", File(p.dest, "d1/f1.bin").isFile && File(p.dest, "empty").isDirectory)

    // Data that is gone while the journal knows it: a file deleted, one cut short, one too long (cut back, its data is there).
    File(p.dest, "d4/f4.bin").delete()
    RandomAccessFile(File(p.dest, "d0/f0.bin"), "rw").use { it.setLength(10L * CHUNK + 7) }
    RandomAccessFile(File(p.dest, "d2/f2.bin"), "rw").use { it.setLength(999) }
    val shop3 = Shop()
    check("after files were spoiled it ends well", StoreDownload(shop3).run(p, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(p))
    check("only the lost chunks were fetched", shop3.fetched.get() == 1 + 31, shop3.fetched.get())

    // The journal lost, a file unfinished: what is there is taken over.
    File(work, "journal").deleteRecursively()
    RandomAccessFile(File(p.dest, "d3/f3.bin"), "rw").use { it.setLength(50L * CHUNK) }
    val shop4 = Shop()
    check("without its journal it ends well", StoreDownload(shop4).run(p, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(p))
    check("... and takes over an unfinished file", shop4.fetched.get() == 10, shop4.fetched.get())

    // What 0.3.15 left: every file at its full length, zeros, the journal knowing nothing of them.
    val q = plan(File(root, "c"))
    for (f in q.files) File(q.dest, f.path).let { it.parentFile.mkdirs(); RandomAccessFile(it, "rw").use { r -> r.setLength(f.size) } }
    check("files left at full length and empty are filled", StoreDownload(Shop()).run(q, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(q))

    // A removable drive (a USB drive, a memory card), slower than the network: what is fetched never runs far ahead of
    // what is forced to the drive and recorded, so a pause or a cancel has little to wait for. Without that hold the
    // made-up store, which answers at once, would have the whole game fetched before the first force.
    run {
        val u = plan(File(root, "u")); val shopU = Shop()
        val all = u.files.sumOf { it.chunks.size }
        val journalU = File(File(root, "u"), "journal/journal.txt")
        val ahead = AtomicLong()
        shopU.onFetch = {
            val recorded = if (journalU.isFile) journalU.readLines().count { it.startsWith("c\t") } else 0
            ahead.accumulateAndGet((shopU.fetched.get() - recorded).toLong()) { a, b -> maxOf(a, b) }
        }
        val downU = StoreDownload(shopU).apply { removableDrive = true; unsyncedMax = 8L * CHUNK }
        check("a download to a removable drive ends well", downU.run(u, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(u))
        // 8 chunks may wait for the force, one more crosses the line, 8 workers each hold one, and a force is under way.
        check("... and never fetches far ahead of what the drive holds", ahead.get() <= 8 + 1 + 8 + 8 && all > 100, "${ahead.get()} of $all chunks ahead at most")

        // Paused in the middle: little is left to force, so the pause comes at once, and it goes on from there.
        val v = plan(File(root, "v")); val shopV = Shop()
        var stopV = false
        shopV.onFetch = { if (shopV.fetched.get() >= 30) stopV = true }
        val downV = StoreDownload(shopV).apply { removableDrive = true; unsyncedMax = 8L * CHUNK }
        val t0 = System.nanoTime()
        val outV = downV.run(v, 8, quiet, { stopV })
        val ms = (System.nanoTime() - t0) / 1_000_000
        check("a download to a removable drive pauses in the middle", outV == StoreDownload.Outcome.PAUSED && shopV.fetched.get() < all, "${shopV.fetched.get()} of $all fetched, $ms ms")
        val shopW = Shop()
        check("... and goes on to the end", StoreDownload(shopW).apply { removableDrive = true }.run(v, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(v))
    }

    // A file the drive will not open for writing (on the phone: "open failed: EIO" for one damaged entry of an NTFS
    // drive; here a folder standing where the file belongs): it is removed, made anew and downloaded again, and the
    // download ends. When it cannot be removed (the folder holds something), the run ends saying which file it was.
    run {
        val x = plan(File(root, "x"))
        check("a download to check the repair of a file ends well", StoreDownload(Shop()).run(x, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(x))
        val broken = File(x.dest, "d3/f3.bin")
        broken.delete(); broken.mkdirs()
        val shopX = Shop()
        val lines = ArrayList<String>()
        val outX = runCatching { StoreDownload(shopX) { synchronized(lines) { lines += it } }.run(x, 8, quiet, { false }) }
        check("a file that cannot be opened is removed and downloaded again", outX.getOrNull() == StoreDownload.Outcome.DONE && complete(x), outX.exceptionOrNull() ?: shopX.fetched.get())
        // The chunks the 8 workers held when the file would not open were fetched for nothing and are fetched again.
        val own = x.files[3].chunks.size
        check("... only that file", shopX.fetched.get() in own..own + 8, "${shopX.fetched.get()} for $own chunks")
        check("... and the log says what was found and done", lines.any { it.contains("cannot be written") } && lines.any { it.contains("made anew") })

        // One that cannot be removed (the folder holds something) is moved aside, and the file downloaded again.
        broken.delete(); broken.mkdirs(); File(broken, "in the way").writeText("x")
        val downY = StoreDownload(Shop())
        val outY = runCatching { downY.run(x, 8, quiet, { false }) }
        val asideY = File(x.dest, StoreDownload.ASIDE_DIR).list().orEmpty()
        check("one that cannot be removed is moved aside and downloaded again", outY.getOrNull() == StoreDownload.Outcome.DONE && complete(x) &&
            downY.setAside == 1 && asideY.size == 1, outY.exceptionOrNull() ?: asideY.toList())
    }

    // The entry of the user's drive: it can be neither opened, removed, moved nor made anew under its name, while the
    // rest of its folder is fine. The folder is set aside with it; the other files keep their paths and their data.
    run {
        fun sameFolder(work: File): StoreDownload.Plan {
            val p0 = plan(work)
            val files = p0.files.mapIndexed { fi, f -> StoreDownload.Item("d/f$fi.bin", f.size, f.hash, f.group, f.chunks, false) }
            return StoreDownload.layOut("Test", File(work, "game"), File(work, "journal"), files, listOf("empty"), emptyList(), emptyList(), "v1")
        }
        val z = sameFolder(File(root, "z"))
        check("a download into one folder ends well", StoreDownload(Shop()).run(z, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(z))
        val stuck = File(z.dest, "d/f3.bin")
        val folder = stuck.parentFile
        // Unfinished, as on the drive: there is something left to write into it.
        RandomAccessFile(stuck, "rw").use { it.setLength(10L * CHUNK) }
        // The entry is refused until its folder has been moved away (the new folder of the same name is sound).
        var damaged = true
        val refuse: (String, File) -> java.io.IOException? = { op, f ->
            if (op == "rename" && f == folder) damaged = false
            if (damaged && f == stuck) java.io.IOException("$op failed: EIO (I/O error)") else null
        }
        val shopZ = Shop()
        val linesZ = ArrayList<String>()
        val downZ = StoreDownload(shopZ) { synchronized(linesZ) { linesZ += it } }.apply { fault = refuse }
        val outZ = runCatching { downZ.run(z, 8, quiet, { false }) }
        val ownZ = z.files[3].chunks.size
        check("a file the drive refuses in every way is downloaded again in a folder made anew", outZ.getOrNull() == StoreDownload.Outcome.DONE && complete(z),
            outZ.exceptionOrNull() ?: linesZ.lastOrNull())
        check("... only that file, the others kept where they were", shopZ.fetched.get() in ownZ..ownZ + 8 && downZ.setAside == 1, "${shopZ.fetched.get()} fetched for $ownZ chunks")
        check("... and the refused entry lies aside, out of the game's folder", File(z.dest, StoreDownload.ASIDE_DIR).list().orEmpty().size == 1 &&
            !File(z.dest, "d" + StoreDownload.NEW_SUFFIX).exists())

        // A drive that refuses the folder's move as well: the folder is put back as it was, and the run says which file.
        val w = sameFolder(File(root, "w"))
        check("a second download into one folder ends well", StoreDownload(Shop()).run(w, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(w))
        val stuckW = File(w.dest, "d/f3.bin")
        RandomAccessFile(stuckW, "rw").use { it.setLength(10L * CHUNK) }
        val downW = StoreDownload(Shop()).apply { fault = { op, f -> if (f == stuckW || (op == "rename" && f == stuckW.parentFile)) java.io.IOException("$op failed: EIO (I/O error)") else null } }
        val outW = runCatching { downW.run(w, 8, quiet, { false }) }
        check("when nothing can be done the run ends with the file's name", outW.exceptionOrNull()?.message?.contains("d/f3.bin could not be written") == true, outW.exceptionOrNull() ?: outW.getOrNull())
        val othersW = w.files.filterIndexed { i, _ -> i != 3 }.all { f -> File(w.dest, f.path).let { it.isFile && it.length() == f.size } }
        check("... and its folder is as it was", othersW && stuckW.length() == 10L * CHUNK && !File(w.dest, "d" + StoreDownload.NEW_SUFFIX).exists())
    }

    // Another version of the game in the folder, no journal (an installed game repaired): what is the same stays, also in
    // a file that is longer there; the room asked for is not that of data written over old data.
    File(work, "journal").deleteRecursively()
    RandomAccessFile(File(p.dest, "d3/f3.bin"), "rw").use { it.seek(59L * CHUNK); it.write(ByteArray(3 * CHUNK) { 7 }) }
    RandomAccessFile(File(p.dest, "d0/f0.bin"), "rw").use { it.seek(2L * CHUNK); it.write(ByteArray(CHUNK) { 7 }) }
    val shop5 = Shop(); val down5 = StoreDownload(shop5)
    val before = File(p.dest, "d3/f3.bin").length()
    val (_, journal5) = down5.adoptExisting(p)
    check("a look at another version's files changes none of them", File(p.dest, "d3/f3.bin").length() == before && before > p.files[3].size)
    check("... and finds what differs", down5.remaining(p, journal5) == 2L * CHUNK, down5.remaining(p, journal5))
    check("... for which no new room is asked", down5.roomNeeded(p, journal5) == StoreDownload.MARGIN, down5.roomNeeded(p, journal5))
    check("it is repaired", down5.run(p, 8, quiet, { false }) == StoreDownload.Outcome.DONE && complete(p))
    check("... with only the differing chunks fetched", shop5.fetched.get() == 2, shop5.fetched.get())

    println(if (failures == 0) "store files: OK" else "store files: FAILED $failures")
    kotlin.system.exitProcess(if (failures == 0) 0 else 1)
}
