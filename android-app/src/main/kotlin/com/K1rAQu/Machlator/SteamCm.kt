package com.K1rAQu.Machlator

import java.net.InetSocketAddress
import java.net.Socket
import java.util.concurrent.Callable
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/**
 * Steam connection-manager endpoints for mainland-China networks.
 *
 * The directory API (api.steampowered.com) is itself unreliable there, and JavaSteam's own selection tries one CM
 * at a time with a five-second timeout. We therefore keep a small seeded list of well-known CM endpoints (Hong
 * Kong / Singapore / Tokyo / Seattle, WebSocket 443 first, then the legacy TCP port) and probe them in parallel:
 * a CM that completes a TLS handshake is usable and is handed to JavaSteam or to Valve's native client without
 * waiting for blocked endpoints to time out one after another.
 */
object SteamCm {
    val SEED_ENDPOINTS = listOf(
        "cmp1-hkg1.steamserver.net:443",
        "cmp2-hkg1.steamserver.net:443",
        "cmp3-hkg1.steamserver.net:443",
        "cmp1-sgp1.steamserver.net:443",
        "cmp2-sgp1.steamserver.net:443",
        "cmp1-tyo3.steamserver.net:443",
        "cmp2-tyo3.steamserver.net:443",
        "cmp1-sea1.steamserver.net:443",
        "cmp2-sea1.steamserver.net:443",
        "ext1-hkg1.steamserver.net:27017",
        "ext1-sgp1.steamserver.net:27017",
    )

    fun hostPort(endpoint: String): Pair<String, Int>? {
        val at = endpoint.lastIndexOf(':')
        if (at <= 0) return null
        val port = endpoint.substring(at + 1).toIntOrNull()?.takeIf { it in 1..65535 } ?: return null
        val host = endpoint.substring(0, at).trim('[', ']').takeIf { it.isNotEmpty() } ?: return null
        return host to port
    }

    private fun probe(endpoint: String, timeoutMs: Int): Boolean {
        val (host, port) = hostPort(endpoint) ?: return false
        return try {
            if (port == 27017) {
                Socket().use { s ->
                    s.connect(InetSocketAddress(host, port), timeoutMs)
                    true
                }
            } else {
                // Any HTTP status (403/400/404) after the TLS handshake proves this CM is reachable; a blocked
                // or black-holed endpoint throws or times out.
                val c = Https.open("https://$host:$port/")
                c.connectTimeout = timeoutMs
                c.readTimeout = timeoutMs
                try { c.responseCode; true } catch (e: Exception) { false } finally { c.disconnect() }
            }
        } catch (e: Exception) { false }
    }

    /** Probes [endpoints] at once and returns the reachable ones in their original priority order. */
    fun reachable(endpoints: List<String>, timeoutMs: Int = 1300, maxWaitMs: Long = 2200): List<String> {
        if (endpoints.isEmpty()) return emptyList()
        val pool = Executors.newFixedThreadPool(minOf(endpoints.size, 16))
        try {
            val futures = endpoints.map { ep -> pool.submit(Callable { if (probe(ep, timeoutMs)) ep else null }) }
            val deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(maxWaitMs)
            val ok = HashSet<String>()
            for ((i, f) in futures.withIndex()) {
                val left = ((deadline - System.nanoTime()) / 1_000_000L).coerceAtLeast(0L)
                try {
                    val r = f.get(left, TimeUnit.MILLISECONDS)
                    if (r != null) ok.add(r)
                } catch (_: Exception) { f.cancel(true) }
            }
            return endpoints.filter { it in ok }
        } finally {
            pool.shutdownNow()
        }
    }
}
