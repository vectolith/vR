package com.vectolith.vr.library

import android.content.Context
import android.net.Uri
import org.json.JSONArray
import org.json.JSONObject
import java.util.Locale

class GameLibrary(context: Context) {
    private val preferences = context.getSharedPreferences("vr_library", Context.MODE_PRIVATE)

    fun entries(): List<GameEntry> {
        val raw = preferences.getString(KEY_ENTRIES, "[]") ?: "[]"
        return runCatching {
            val array = JSONArray(raw)
            (0 until array.length()).map { index ->
                val item = array.getJSONObject(index)
                GameEntry(
                    name = item.getString("name"),
                    uri = item.getString("uri"),
                    platform = item.optString("platform", "Unknown")
                )
            }
        }.getOrDefault(emptyList())
    }

    fun add(uri: Uri, displayName: String) {
        val current = entries().filterNot { it.uri == uri.toString() }.toMutableList()
        current.add(GameEntry(displayName, uri.toString(), detectPlatform(displayName)))
        val array = JSONArray()
        current.forEach { entry ->
            array.put(JSONObject().apply {
                put("name", entry.name)
                put("uri", entry.uri)
                put("platform", entry.platform)
            })
        }
        preferences.edit().putString(KEY_ENTRIES, array.toString()).apply()
    }

    private fun detectPlatform(displayName: String): String {
        return when (displayName.substringAfterLast('.', "").lowercase(Locale.ROOT)) {
            "iso", "cso", "pbp" -> "PSP candidate · format only"
            else -> "Unknown · not validated"
        }
    }

    companion object {
        private const val KEY_ENTRIES = "entries"
    }
}
