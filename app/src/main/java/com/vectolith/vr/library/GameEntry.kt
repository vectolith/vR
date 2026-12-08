package com.vectolith.vr.library

data class GameEntry(
    val name: String,
    val uri: String,
    val platform: String = "Unknown"
)
