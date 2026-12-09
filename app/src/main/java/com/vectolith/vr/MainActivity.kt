package com.vectolith.vr

import android.content.Intent
import android.database.Cursor
import android.net.Uri
import android.os.Bundle
import android.provider.OpenableColumns
import androidx.activity.ComponentActivity
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.FilterChip
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.mutableStateListOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.vectolith.vr.library.GameEntry
import com.vectolith.vr.library.GameLibrary

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val displayPreferences = getSharedPreferences(DISPLAY_PREFERENCES, MODE_PRIVATE)
        val initialRefreshRate = displayPreferences.getInt(KEY_REFRESH_RATE, DEFAULT_REFRESH_RATE)
            .takeIf { it in SUPPORTED_REFRESH_RATES }
            ?: DEFAULT_REFRESH_RATE
        applyPreferredRefreshRate(initialRefreshRate)
        val library = GameLibrary(this)

        setContent {
            val games = remember { mutableStateListOf<GameEntry>().apply { addAll(library.entries()) } }
            val selectedRefreshRate = remember { mutableStateOf(initialRefreshRate) }
            val picker = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
                if (uri != null) {
                    runCatching {
                        contentResolver.takePersistableUriPermission(
                            uri,
                            Intent.FLAG_GRANT_READ_URI_PERMISSION
                        )
                    }
                    val name = queryDisplayName(uri)
                    library.add(uri, name)
                    games.clear()
                    games.addAll(library.entries())
                }
            }

            MaterialTheme(
                colorScheme = darkColorScheme(
                    primary = Color(0xFFB69CFF),
                    secondary = Color(0xFF9B8CC8),
                    background = Color(0xFF090A10),
                    surface = Color(0xFF171622)
                )
            ) {
                Surface(
                    modifier = Modifier.fillMaxSize(),
                    color = Color(0xFF090A10)
                ) {
                    Column(
                        modifier = Modifier.fillMaxSize().padding(horizontal = 20.dp, vertical = 24.dp)
                    ) {
                        Text("vR", color = Color(0xFFF5F3FF), fontSize = 34.sp)
                        Text(
                            "YOUR EMULATION CONSOLE",
                            color = Color(0xFF9B8CC8),
                            fontSize = 11.sp,
                            letterSpacing = 2.sp
                        )
                        Spacer(Modifier.height(28.dp))
                        Text("LIBRARY", color = Color(0xFFB9A8F4), fontSize = 12.sp, letterSpacing = 2.sp)
                        Spacer(Modifier.height(10.dp))
                        Card(
                            colors = CardDefaults.cardColors(containerColor = Color(0xFF171622)),
                            shape = RoundedCornerShape(18.dp),
                            modifier = Modifier.fillMaxWidth()
                        ) {
                            Column(Modifier.padding(18.dp)) {
                                Text(
                                    if (games.isEmpty()) "Your library is empty" else "${games.size} games in your library",
                                    color = Color.White,
                                    fontSize = 20.sp
                                )
                                Spacer(Modifier.height(6.dp))
                                Text(
                                    "Import your own game files. vR keeps document references and never copies or modifies source files.",
                                    color = Color(0xFFAAA6B8),
                                    fontSize = 13.sp
                                )
                                Spacer(Modifier.height(14.dp))
                                Button(onClick = { picker.launch(arrayOf("*/*")) }) {
                                    Text("Import game file")
                                }
                            }
                        }
                        Spacer(Modifier.height(24.dp))
                        Text("PLATFORMS", color = Color(0xFFB9A8F4), fontSize = 12.sp, letterSpacing = 2.sp)
                        Spacer(Modifier.height(10.dp))
                        Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                            listOf(
                                listOf("PSP · BUILDING", "PS3 · RESEARCH"),
                                listOf("PS4 · RESEARCH", "PS5 · RESEARCH")
                            ).forEach { systems ->
                                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                    systems.forEach { system ->
                                        Surface(
                                            color = Color(0xFF211D31),
                                            shape = RoundedCornerShape(10.dp)
                                        ) {
                                            Text(
                                                system,
                                                color = Color(0xFFD9D0FF),
                                                modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
                                                fontSize = 11.sp
                                            )
                                        }
                                    }
                                }
                            }
                        }
                        Spacer(Modifier.height(12.dp))
                        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                            Text(
                                "REFRESH RATE",
                                color = Color(0xFFB9A8F4),
                                modifier = Modifier.padding(vertical = 10.dp),
                                fontSize = 11.sp,
                                letterSpacing = 1.sp
                            )
                            SUPPORTED_REFRESH_RATES.forEach { refreshRate ->
                                FilterChip(
                                    selected = selectedRefreshRate.value == refreshRate,
                                    onClick = {
                                        selectedRefreshRate.value = refreshRate
                                        displayPreferences.edit()
                                            .putInt(KEY_REFRESH_RATE, refreshRate)
                                            .apply()
                                        applyPreferredRefreshRate(refreshRate)
                                    },
                                    label = { Text("${refreshRate}Hz") }
                                )
                            }
                        }
                        Spacer(Modifier.height(24.dp))
                        Text("IMPORTED CONTENT · NOT YET LAUNCHABLE", color = Color(0xFFB9A8F4), fontSize = 12.sp, letterSpacing = 2.sp)
                        Spacer(Modifier.height(8.dp))
                        if (games.isEmpty()) {
                            Text("Imported titles will appear here.", color = Color(0xFF777383), fontSize = 13.sp)
                        } else {
                            LazyColumn(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                                items(games, key = { it.uri }) { game ->
                                    Card(
                                        colors = CardDefaults.cardColors(containerColor = Color(0xFF171622)),
                                        modifier = Modifier.fillMaxWidth()
                                    ) {
                                        Column(Modifier.padding(14.dp)) {
                                            Text(game.name, color = Color.White, fontSize = 14.sp)
                                            Text(game.platform, color = Color(0xFFAAA6B8), fontSize = 11.sp)
                                        }
                                    }
                                }
                            }
                        }
                        Spacer(Modifier.weight(1f))
                        val runtimeStatus = remember { runCatching { "${NativeRuntime.runtimeName()} ${NativeRuntime.runtimeVersion()} · ${NativeRuntime.coreCount()} cores" }.getOrElse { "Native runtime unavailable" } }
                        Text(runtimeStatus, color = Color(0xFF696579), fontSize = 10.sp)
                    }
                }
            }
        }
    }

    private fun applyPreferredRefreshRate(refreshRate: Int) {
        window.attributes = window.attributes.apply {
            preferredRefreshRate = refreshRate.toFloat()
        }
    }

    private fun queryDisplayName(uri: Uri): String {
        var cursor: Cursor? = null
        return try {
            cursor = contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)
            if (cursor != null && cursor.moveToFirst()) {
                cursor.getString(cursor.getColumnIndexOrThrow(OpenableColumns.DISPLAY_NAME))
            } else {
                uri.lastPathSegment ?: "Unknown game file"
            }
        } catch (_: Exception) {
            uri.lastPathSegment ?: "Unknown game file"
        } finally {
            cursor?.close()
        }
    }

    private companion object {
        const val DISPLAY_PREFERENCES = "vr_display"
        const val KEY_REFRESH_RATE = "preferred_refresh_rate"
        const val DEFAULT_REFRESH_RATE = 120
        val SUPPORTED_REFRESH_RATES = listOf(60, 120)
    }
}
