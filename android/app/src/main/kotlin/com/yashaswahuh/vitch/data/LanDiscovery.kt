package com.yashaswahuh.vitch.data

import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.coroutineScope
import kotlinx.coroutines.withContext
import java.util.concurrent.ConcurrentHashMap
import kotlinx.serialization.json.Json
import java.net.DatagramPacket
import java.net.DatagramSocket
import java.net.Inet4Address
import java.net.InetAddress
import java.net.NetworkInterface
import java.net.SocketTimeoutException

object LanDiscovery {
    const val DISCOVERY_PORT = 47621
    private const val PROBE_PAYLOAD = "VITCH_DISCOVER_V1"

    private val json = Json { ignoreUnknownKeys = true; isLenient = true }

    fun parseDiscoveryReply(payload: String, senderIp: String): DiscoveredHost? {
        return runCatching {
            val parsed = json.decodeFromString(DiscoveredHost.serializer(), payload)
            parsed.copy(ip = senderIp)
        }.getOrNull()
    }

    suspend fun scanOnce(timeoutMs: Int = 1100): List<DiscoveredHost> = withContext(Dispatchers.IO) {
        val found = LinkedHashMap<String, DiscoveredHost>()
        val sockets = mutableListOf<DatagramSocket>()
        try {
            val probeBytes = PROBE_PAYLOAD.toByteArray(Charsets.UTF_8)

            // Default wildcard socket for standard Wi-Fi LAN broadcast
            val defaultSock = DatagramSocket().apply {
                broadcast = true
                soTimeout = 180
            }
            sockets.add(defaultSock)
            runCatching {
                defaultSock.send(DatagramPacket(probeBytes, probeBytes.size, InetAddress.getByName("255.255.255.255"), DISCOVERY_PORT))
            }

            // Also bind per active IPv4 interface (covers Android Personal Hotspot AP subnets when 5G is default route)
            runCatching {
                val ifaces = NetworkInterface.getNetworkInterfaces()
                while (ifaces != null && ifaces.hasMoreElements()) {
                    val ni = ifaces.nextElement()
                    if (!ni.isUp || ni.isLoopback) continue
                    for (ia in ni.interfaceAddresses) {
                        val localAddr = ia.address
                        val bc = ia.broadcast
                        if (localAddr is Inet4Address && bc is Inet4Address) {
                            runCatching {
                                defaultSock.send(DatagramPacket(probeBytes, probeBytes.size, bc, DISCOVERY_PORT))
                            }
                            runCatching {
                                val ifSock = DatagramSocket(0, localAddr).apply {
                                    broadcast = true
                                    soTimeout = 120
                                }
                                sockets.add(ifSock)
                                ifSock.send(DatagramPacket(probeBytes, probeBytes.size, bc, DISCOVERY_PORT))
                            }
                        }
                    }
                }
            }

            val deadline = System.currentTimeMillis() + timeoutMs
            val concurrent = ConcurrentHashMap<String, DiscoveredHost>()
            coroutineScope {
                sockets.map { socket ->
                    async(Dispatchers.IO) {
                        val buf = ByteArray(1024)
                        while (System.currentTimeMillis() < deadline) {
                            val pkt = DatagramPacket(buf, buf.size)
                            try {
                                socket.receive(pkt)
                                val ip = pkt.address?.hostAddress ?: continue
                                val text = String(pkt.data, pkt.offset, pkt.length, Charsets.UTF_8)
                                val host = parseDiscoveryReply(text, ip)
                                if (host != null && host.name == "VItch") {
                                    concurrent["$ip:${host.port}"] = host
                                }
                            } catch (_: SocketTimeoutException) {
                                // Retry until deadline expires.
                            } catch (_: Exception) {
                                break
                            }
                        }
                    }
                }.awaitAll()
            }
            found.putAll(concurrent)
        } catch (_: Exception) {
            // Wi-Fi offline or broadcast blocked; caller falls back to USB/Manual IP.
        } finally {
            for (s in sockets) runCatching { s.close() }
        }
        found.values.toList()
    }
}
