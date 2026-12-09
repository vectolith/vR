package com.vectolith.vr.library

import android.content.ContentValues
import android.content.Context
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import android.net.Uri
import org.json.JSONArray
import java.util.Locale

class GameLibrary(context: Context) {
    private val appContext = context.applicationContext
    private val database = LibraryDatabase(appContext)

    init {
        migrateLegacyPreferences()
    }

    fun entries(): List<GameEntry> {
        val result = mutableListOf<GameEntry>()
        database.readableDatabase.query(
            LibraryDatabase.TABLE,
            arrayOf(LibraryDatabase.COLUMN_NAME, LibraryDatabase.COLUMN_URI, LibraryDatabase.COLUMN_PLATFORM),
            null,
            null,
            null,
            null,
            "${LibraryDatabase.COLUMN_NAME} COLLATE NOCASE ASC"
        ).use { cursor ->
            while (cursor.moveToNext()) {
                result += GameEntry(
                    name = cursor.getString(cursor.getColumnIndexOrThrow(LibraryDatabase.COLUMN_NAME)),
                    uri = cursor.getString(cursor.getColumnIndexOrThrow(LibraryDatabase.COLUMN_URI)),
                    platform = cursor.getString(cursor.getColumnIndexOrThrow(LibraryDatabase.COLUMN_PLATFORM))
                )
            }
        }
        return result
    }

    fun add(uri: Uri, displayName: String) {
        val values = ContentValues().apply {
            put(LibraryDatabase.COLUMN_NAME, displayName)
            put(LibraryDatabase.COLUMN_URI, uri.toString())
            put(LibraryDatabase.COLUMN_PLATFORM, detectPlatform(displayName))
        }
        database.writableDatabase.insertWithOnConflict(
            LibraryDatabase.TABLE,
            null,
            values,
            SQLiteDatabase.CONFLICT_REPLACE
        )
    }

    private fun detectPlatform(displayName: String): String {
        return when (displayName.substringAfterLast('.', "").lowercase(Locale.ROOT)) {
            "iso", "cso", "pbp", "elf" -> "PSP candidate · format only"
            else -> "Unknown · not validated"
        }
    }

    private fun migrateLegacyPreferences() {
        val preferences = appContext.getSharedPreferences("vr_library", Context.MODE_PRIVATE)
        if (preferences.getBoolean(KEY_MIGRATED, false)) return

        val legacyEntries = runCatching {
            val array = JSONArray(preferences.getString(KEY_ENTRIES, "[]") ?: "[]")
            (0 until array.length()).mapNotNull { index ->
                runCatching {
                    val item = array.getJSONObject(index)
                    GameEntry(
                        name = item.getString("name"),
                        uri = item.getString("uri"),
                        platform = item.optString("platform", detectPlatform(item.getString("name")))
                    )
                }.getOrNull()
            }
        }.getOrDefault(emptyList())

        val db = database.writableDatabase
        db.beginTransaction()
        try {
            legacyEntries.forEach { entry ->
                val values = ContentValues().apply {
                    put(LibraryDatabase.COLUMN_NAME, entry.name)
                    put(LibraryDatabase.COLUMN_URI, entry.uri)
                    put(LibraryDatabase.COLUMN_PLATFORM, entry.platform)
                }
                db.insertWithOnConflict(
                    LibraryDatabase.TABLE,
                    null,
                    values,
                    SQLiteDatabase.CONFLICT_IGNORE
                )
            }
            db.setTransactionSuccessful()
            preferences.edit().putBoolean(KEY_MIGRATED, true).apply()
        } finally {
            db.endTransaction()
        }
    }

    companion object {
        private const val KEY_ENTRIES = "entries"
        private const val KEY_MIGRATED = "sqlite_migration_complete"
    }
}

private class LibraryDatabase(context: Context) :
    SQLiteOpenHelper(context, DATABASE_NAME, null, DATABASE_VERSION) {

    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL(
            "CREATE TABLE ${TABLE} (" +
                "${COLUMN_URI} TEXT NOT NULL PRIMARY KEY, " +
                "${COLUMN_NAME} TEXT NOT NULL, " +
                "${COLUMN_PLATFORM} TEXT NOT NULL)"
        )
        db.execSQL("CREATE INDEX idx_vr_library_name ON ${TABLE}(${COLUMN_NAME} COLLATE NOCASE)")
    }

    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) {
        // Schema migrations are versioned here; never drop imported library records.
    }

    companion object {
        const val TABLE = "games"
        const val COLUMN_NAME = "name"
        const val COLUMN_URI = "uri"
        const val COLUMN_PLATFORM = "platform"
        private const val DATABASE_NAME = "vr_library.db"
        private const val DATABASE_VERSION = 1
    }
}
