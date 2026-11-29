#include "lambo_wdc.h"

#include <jni.h>

namespace {

std::filesystem::path path_from_java(JNIEnv* env, jstring value) {
    const char* chars = env->GetStringUTFChars(value, nullptr);
    if (!chars) return {};
    const std::filesystem::path path(chars);
    env->ReleaseStringUTFChars(value, chars);
    return path;
}

} // namespace

extern "C" JNIEXPORT jint JNICALL
Java_io_github_alondero_lamborghinirecomp_WdcSetup_nativeStatus(JNIEnv* env, jclass, jstring profile) {
    try {
        return static_cast<jint>(lambo::wdc::read_profile(path_from_java(env, profile)).state);
    } catch (const std::exception&) {
        return static_cast<jint>(lambo::wdc::State::Invalid);
    }
}

extern "C" JNIEXPORT jstring JNICALL
Java_io_github_alondero_lamborghinirecomp_WdcSetup_nativeSetEnabled(JNIEnv* env, jclass, jstring profile, jboolean enabled) {
    try {
        const auto error = lambo::wdc::set_enabled(path_from_java(env, profile), enabled);
        return env->NewStringUTF(error.c_str());
    } catch (const std::exception&) {
        return env->NewStringUTF("Could not save the course selection.");
    }
}

extern "C" JNIEXPORT jstring JNICALL
Java_io_github_alondero_lamborghinirecomp_WdcSetup_nativePrepare(JNIEnv* env, jclass, jstring profile, jstring rom, jobject progress) {
    try {
        const jmethodID update = env->GetMethodID(env->GetObjectClass(progress), "update", "(I)Z");
        if (!update) return nullptr;
        const auto error = lambo::wdc::prepare(path_from_java(env, profile), path_from_java(env, rom),
            [env, progress, update](unsigned count) {
                const bool keep_going = env->CallBooleanMethod(progress, update, static_cast<jint>(count));
                return keep_going && !env->ExceptionCheck();
            });
        return env->ExceptionCheck() ? nullptr : env->NewStringUTF(error.c_str());
    } catch (const std::exception&) {
        return env->NewStringUTF("Could not prepare the courses.");
    }
}
