package app.nativespotify

import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ClientIdSetupTest {
    @Test
    fun acceptsTrimmedHexClientIds() {
        assertTrue(clientIdValid("0123456789abcdef0123456789ABCDEF"))
        assertTrue(clientIdValid("  0123456789abcdef0123456789abcdef\n"))
        assertFalse(clientIdValid("0123456789abcdef"))
        assertFalse(clientIdValid("0123456789abcdef 0123456789abcdef"))
    }

    @Test
    fun hintsMatchTheDesktopWording() {
        assertNull(clientIdHint(""))
        assertNull(clientIdHint("   "))
        assertNull(clientIdHint("0123456789abcdef0123456789abcdef"))
        assertEquals("8 of 32 characters", clientIdHint("0123abcd"))
        assertEquals("Too long: a Client ID has exactly 32 characters.",
            clientIdHint("0123456789abcdef0123456789abcdef0"))
        assertEquals("A Client ID only has letters a to f and digits. Copy it from your app's page.",
            clientIdHint("https://developer.spotify.com/dashboard"))
    }

    @Test
    fun redirectUriMatchesTheSharedCore() {
        val header = File("../../src/core/core.h").readText()

        assertTrue(header.contains("#define REDIRECT_URI \"$REDIRECT_URI\""))
    }
}
