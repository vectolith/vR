package com.vectolith.vr

object NativeRuntime {
    init {
        System.loadLibrary("vr_runtime")
    }

    external fun runtimeName(): String
    external fun runtimeVersion(): String
    external fun coreCount(): Int
}
