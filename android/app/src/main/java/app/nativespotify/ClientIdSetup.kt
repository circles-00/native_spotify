package app.nativespotify

internal const val REDIRECT_URI = "http://127.0.0.1:43821/callback"

private fun Char.isHexDigit() = this in '0'..'9' || this in 'a'..'f' || this in 'A'..'F'

internal fun clientIdValid(text: String): Boolean {
    val clean = text.trim()

    return clean.length == 32 && clean.all { it.isHexDigit() }
}

// NOTE: Mirrors client_id_hint in src/core/core.c so both platforms say the same thing.
internal fun clientIdHint(text: String): String? {
    val clean = text.trim()

    if (clean.isEmpty()) {
        return null
    }

    if (!clean.all { it.isHexDigit() }) {
        return "A Client ID only has letters a to f and digits. Copy it from your app's page."
    }

    if (clean.length < 32) {
        return "${clean.length} of 32 characters"
    }

    if (clean.length > 32) {
        return "Too long: a Client ID has exactly 32 characters."
    }

    return null
}
