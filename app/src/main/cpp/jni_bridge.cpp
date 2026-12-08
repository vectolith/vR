#include <jni.h>
#include "core_api.h"

namespace {
vr_runtime_info runtime_info() {
    vr_runtime_info info{};
    info.struct_size = sizeof(vr_runtime_info);
    (void)vr_runtime_get_info(&info);
    return info;
}
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_vectolith_vr_NativeRuntime_runtimeName(JNIEnv* env, jobject) {
    const auto info = runtime_info();
    return env->NewStringUTF(info.name);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_vectolith_vr_NativeRuntime_runtimeVersion(JNIEnv* env, jobject) {
    const auto info = runtime_info();
    return env->NewStringUTF(info.version);
}

extern "C" JNIEXPORT jint JNICALL
Java_com_vectolith_vr_NativeRuntime_coreCount(JNIEnv*, jobject) {
    const auto info = runtime_info();
    return static_cast<jint>(info.registered_core_count);
}
