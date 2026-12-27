#include "patpat/Crash.h"
#include "patpat/Hooks.h"
#include "patpat/Settings.h"
#include "patpat/Status.h"

#include <cstring>
#include <dlfcn.h>

#include <pl/Mod.hpp>
#include <pl/memory/Hook.hpp>

namespace {

void* (*gDlopen)(char const*, int) = nullptr;
thread_local bool gInstalling      = false;

void install() {
    gInstalling = true;
    patpat::installHooks();
    gInstalling = false;
}

// The game library may be loaded after the mod.
void* onDlopen(char const* name, int flags) {
    void* library = gDlopen(name, flags);
    if (library != nullptr && name != nullptr && !gInstalling && (flags & RTLD_NOLOAD) == 0
        && std::strstr(name, "libminecraftpe.so") != nullptr) {
        install();
    }
    return library;
}

// Whether the phone speaks Russian.
bool isRussian(JavaVM* vm) {
    JNIEnv* env = nullptr;
    if (vm == nullptr || vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK) {
        return false;
    }
    bool   russian = false;
    jclass locale  = env->FindClass("java/util/Locale");
    if (locale != nullptr) {
        jmethodID getDefault  = env->GetStaticMethodID(locale, "getDefault", "()Ljava/util/Locale;");
        jmethodID getLanguage = env->GetMethodID(locale, "getLanguage", "()Ljava/lang/String;");
        jobject   current     = env->CallStaticObjectMethod(locale, getDefault);
        auto      language    = static_cast<jstring>(env->CallObjectMethod(current, getLanguage));
        if (char const* text = language != nullptr ? env->GetStringUTFChars(language, nullptr) : nullptr) {
            russian = std::strcmp(text, "ru") == 0;
            env->ReleaseStringUTFChars(language, text);
        }
        env->DeleteLocalRef(language);
        env->DeleteLocalRef(current);
        env->DeleteLocalRef(locale);
    }
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
    }
    return russian;
}

class PatPatMod {
public:
    static PatPatMod& instance() {
        static PatPatMod mod;
        return mod;
    }

    bool load(pl::mod::ModContext& context) {
        patpat::crash::load(context.dataDir());
        patpat::status::set(patpat::status::Crash, patpat::crash::report());
        patpat::menu::create(context.dataDir(), context.id(), isRussian(context.javaVm()));
        if (isGameLoaded()) {
            install();
        } else if (void* libdl = dlopen("libdl.so", RTLD_NOW)) {
            if (void* target = dlsym(libdl, "dlopen")) {
                pl::memory::hook(target, reinterpret_cast<void*>(onDlopen), reinterpret_cast<void**>(&gDlopen));
            }
            dlclose(libdl);
        }
        return true;
    }

    bool enable(pl::mod::ModContext&) {
        if (isGameLoaded()) {
            install();
        }
        patpat::status::refresh();
        return true;
    }

private:
    static bool isGameLoaded() {
        void* library = dlopen("libminecraftpe.so", RTLD_NOW | RTLD_NOLOAD);
        if (library != nullptr) {
            dlclose(library);
        }
        return library != nullptr;
    }
};

} // namespace

PL_REGISTER_MOD(PatPatMod, PatPatMod::instance())
