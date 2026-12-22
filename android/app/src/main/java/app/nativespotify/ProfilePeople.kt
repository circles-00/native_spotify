package app.nativespotify

internal fun peopleRequest(browseKind: Int, user: String): String =
    if (user.isNotEmpty()) "browseProfile:$browseKind:$user" else "browse:$browseKind"

internal fun parsePeopleDestination(request: String): Pair<Int, String>? {
    if (request.startsWith("browseProfile:")) {
        val rest = request.removePrefix("browseProfile:")
        val split = rest.indexOf(':')

        if (split <= 0) {
            return null
        }

        val kind = rest.substring(0, split).toIntOrNull() ?: return null
        return kind to rest.substring(split + 1)
    }

    if (request.startsWith("browse:")) {
        val kind = request.removePrefix("browse:").toIntOrNull() ?: return null
        return kind to ""
    }

    return null
}

internal fun profilePeopleKind(browseKind: Int): Int = when (browseKind) {
    BuildConfig.BROWSE_PROFILE_FOLLOWERS -> BuildConfig.PROFILE_PEOPLE_FOLLOWERS
    BuildConfig.BROWSE_PROFILE_FOLLOWING -> BuildConfig.PROFILE_PEOPLE_FOLLOWING
    else -> -1
}

internal fun profilePeopleOwner(expectedUser: String, signedInId: String): String =
    expectedUser.ifEmpty { signedInId }

internal fun profilePeopleMatches(state: ProfilePeopleInfo, expectedBrowseKind: Int, expectedUser: String): Boolean {
    val kind = profilePeopleKind(expectedBrowseKind)

    if (kind < 0 || expectedUser.isEmpty() || state.kind != kind) {
        return false
    }

    return state.user == expectedUser
}

internal fun profileCountValue(known: Boolean, value: Long): Long? =
    if (known && value > 0) value else null

internal fun profileHeaderFor(
    targetUser: String,
    own: CoreProfile,
    viewed: CoreProfile,
    headerReady: Boolean,
): CoreProfile {
    if (targetUser.isBlank()) {
        return own
    }

    if (headerReady && viewed.id == targetUser) {
        return viewed.copy(id = targetUser)
    }

    return CoreProfile(id = targetUser)
}

internal fun profileShowsOwnTop(targetUser: String): Boolean = targetUser.isBlank()

internal fun profilePeoplePreviewDetail(people: List<ProfilePersonInfo>, count: Long?): String {
    val shown = people.take(3)
    val names = shown.joinToString(", ") { it.name.ifBlank { it.user } }

    return when {
        names.isNotEmpty() && count != null && count > shown.size -> "$names and ${count - shown.size} more"
        names.isNotEmpty() -> names
        count != null -> "%,d total".format(count)
        else -> ""
    }
}
