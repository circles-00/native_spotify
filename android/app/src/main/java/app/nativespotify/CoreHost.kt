package app.nativespotify

import android.content.Context
import android.content.Intent
import android.net.Uri
import java.nio.ByteBuffer
import java.security.MessageDigest
import java.util.concurrent.TimeUnit
import okhttp3.HttpUrl.Companion.toHttpUrlOrNull
import okhttp3.MediaType.Companion.toMediaType
import okhttp3.OkHttpClient
import okhttp3.Request
import okhttp3.RequestBody.Companion.toRequestBody

internal object CoreHost {
    private const val BODY_LIMIT = 2L * 1024 * 1024
    private const val ENGINE_KEY_ACCOUNT = "native-spotify-soloist-key"

    private val hosts = setOf("accounts.spotify.com", "api.spotify.com", "lrclib.net")

    private val client = OkHttpClient.Builder()
        .followRedirects(false).followSslRedirects(false)
        .connectTimeout(5, TimeUnit.SECONDS).callTimeout(20, TimeUnit.SECONDS)
        .build()

    @Volatile private var context: Context? = null

    fun initialize(context: Context) {
        this.context = context.applicationContext
    }

    private fun secrets() = Secrets(checkNotNull(context))

    private fun account(name: String) = if (name == ENGINE_KEY_ACCOUNT) "soloist" else "core:$name"

    fun upgradeSignIn(context: Context) {
        val prefs = context.getSharedPreferences("core_host", Context.MODE_PRIVATE)

        if (prefs.getInt("sign_in_version", 0) >= 1) {
            return
        }

        val secrets = Secrets(context)
        secrets.put("catalog", null)
        prefs.edit().putInt("sign_in_version", 1).apply()
    }

    @JvmStatic
    fun http(method: String, url: String, token: ByteArray?, body: ByteArray?, form: Boolean): ByteArray? = runCatching {
        val address = url.toHttpUrlOrNull() ?: return null

        val publicFeed = address.host == "raw.githubusercontent.com" &&
            method == "GET" && token == null && body == null && address.port == 443

        if (address.scheme != "https" || (address.host !in hosts && !publicFeed)) {
            return null
        }

        val type = (if (form) "application/x-www-form-urlencoded" else "application/json").toMediaType()
        val payload = body?.toRequestBody(type) ?: if (method == "GET" || method == "DELETE") null else ByteArray(0).toRequestBody(type)
        val request = Request.Builder().url(address).method(method, payload).header("User-Agent", "NativeController/${BuildConfig.VERSION_NAME}")

        if (token != null) {
            request.header("Authorization", "Bearer ${token.decodeToString()}")
        }

        client.newCall(request.build()).execute().use { response ->
            val source = response.body?.source()

            if (source != null && source.request(BODY_LIMIT + 1)) {
                return null
            }

            val data = source?.readByteArray() ?: ByteArray(0)
            val retry = response.header("Retry-After")?.toIntOrNull()?.coerceIn(0, 86_400) ?: 0
            ByteBuffer.allocate(8 + data.size).putInt(response.code).putInt(retry).put(data).array()
        }
    }.getOrNull()

    @JvmStatic
    fun openUrl(url: String): Boolean {
        val app = context ?: return false
        val uri = Uri.parse(url)

        if (uri.scheme != "https") {
            return false
        }

        return runCatching {
            app.startActivity(Intent(Intent.ACTION_VIEW, uri).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
        }.isSuccess
    }

    @JvmStatic
    fun secretLoad(name: String): ByteArray? = secrets().get(account(name))?.toByteArray()

    @JvmStatic
    fun secretSave(name: String, secret: ByteArray): Boolean =
        runCatching { secrets().put(account(name), secret.decodeToString()) }.isSuccess

    @JvmStatic
    fun secretDelete(name: String): Boolean = runCatching { secrets().put(account(name), null) }.isSuccess

    @JvmStatic
    fun sha256(text: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(text)

    @JvmStatic
    fun wake() {
        Core.requestSnapshot()
    }

    @JvmStatic
    fun engineStart(id: Int, key: ByteArray?): Boolean {
        val app = context ?: return false
        return EngineHost.start(app, id)
    }

    @JvmStatic
    fun engineStop(id: Int) {
        context?.let { EngineHost.stop(it, id) }
    }

    @JvmStatic
    fun engineCommand(command: String, value: Int): Int = EngineHost.transport?.command(command, value) ?: 0

    @JvmStatic
    fun enginePlayback(device: String): ByteArray? = EngineHost.transport?.playback(device)
}
