// SPDX-License-Identifier: MPL-2.0
// Warehouser Companion on Android: the FM-1 over USB-MIDI (android.media.midi, through WarehouserActivity), the data
// folder (Android/data/com.viron.warehouser/files: reachable from a computer over USB) and the file picker.
#ifdef __ANDROID__
#include <jni.h>
#include <android_native_app_glue.h>
#include <string>
#include <thread>
#include "link.h"

extern "C" struct android_app* GetAndroidApp(void);
void PlatPushPicked(const Bytes& d, const std::string& n);
static std::string g_dir;
static SysexSplitter* g_in = nullptr;
static std::mutex g_inM;
static std::string g_name;

// one call into the activity, from any thread
template <class F> static auto WithEnv(F f) -> decltype(f((JNIEnv*)nullptr, (jobject)nullptr, (jclass)nullptr)) {
    android_app* app = GetAndroidApp();
    JNIEnv* env = nullptr; bool attached = false;
    if (app->activity->vm->GetEnv((void**)&env, JNI_VERSION_1_6) != JNI_OK) { app->activity->vm->AttachCurrentThread(&env, nullptr); attached = true; }
    jobject act = app->activity->clazz; jclass cls = env->GetObjectClass(act);
    auto r = f(env, act, cls);
    env->DeleteLocalRef(cls);
    if (attached) app->activity->vm->DetachCurrentThread();
    return r;
}

std::string PlatDataDir() { return g_dir.empty() ? std::string(GetAndroidApp()->activity->internalDataPath) : g_dir; }
std::string PlatShownDir() { return "Android/data/com.viron.warehouser/files"; }
void PlatPick(int kind) { WithEnv([kind](JNIEnv* e, jobject a, jclass c) { e->CallVoidMethod(a, e->GetMethodID(c, "pick", "(I)V"), (jint)kind); return 0; }); }

struct AndroidMidiLink : Link {
    SysexSplitter in;
    AndroidMidiLink() { std::lock_guard<std::mutex> l(g_inM); g_in = &in; }
    ~AndroidMidiLink() override {
        { std::lock_guard<std::mutex> l(g_inM); g_in = nullptr; }
        WithEnv([](JNIEnv* e, jobject a, jclass c) { e->CallVoidMethod(a, e->GetMethodID(c, "midiClose", "()V")); return 0; });
    }
    bool Send(const Bytes& b) override {
        return WithEnv([&](JNIEnv* e, jobject a, jclass c) {
            jbyteArray arr = e->NewByteArray((jsize)b.size());
            e->SetByteArrayRegion(arr, 0, (jsize)b.size(), (const jbyte*)b.data());
            bool ok = e->CallBooleanMethod(a, e->GetMethodID(c, "midiSend", "([B)Z"), arr);
            e->DeleteLocalRef(arr); return ok;
        });
    }
    bool Read(Bytes& b, int ms) override { return in.Pop(b, ms); }
    std::string Name() override { return g_name.empty() ? "USB MIDI" : g_name; }
    bool Alive() override { return WithEnv([](JNIEnv* e, jobject a, jclass c) { return (bool)e->CallBooleanMethod(a, e->GetMethodID(c, "midiAlive", "()Z")); }); }
};
Link* OpenMidiLink(std::string& err) {
    auto* L = new AndroidMidiLink();
    bool ok = WithEnv([](JNIEnv* e, jobject a, jclass c) { return (bool)e->CallBooleanMethod(a, e->GetMethodID(c, "midiOpen", "()Z")); });
    if (!ok) { delete L; err = "no FM-1 found: plug it with a USB OTG cable (and allow the app)"; return nullptr; }
    return L;
}
Link* OpenSimLink(const std::string&, std::string& err) { err = "the simulator runs on the PC only"; return nullptr; }
std::vector<std::string> MidiPortNames() { return { g_name }; }

extern "C" JNIEXPORT void JNICALL Java_com_viron_warehouser_WarehouserActivity_nativeInit(JNIEnv* env, jclass, jstring d) {
    const char* s = env->GetStringUTFChars(d, nullptr); g_dir = s; env->ReleaseStringUTFChars(d, s);
}
extern "C" JNIEXPORT void JNICALL Java_com_viron_warehouser_WarehouserActivity_nativeMidiBytes(JNIEnv* env, jclass, jbyteArray a, jint off, jint n) {
    std::vector<uint8_t> b((size_t)n);
    env->GetByteArrayRegion(a, off, n, (jbyte*)b.data());
    std::lock_guard<std::mutex> l(g_inM);
    if (g_in) g_in->Feed(b.data(), n);
}
extern "C" JNIEXPORT void JNICALL Java_com_viron_warehouser_WarehouserActivity_nativeMidiName(JNIEnv* env, jclass, jstring d) {
    const char* s = env->GetStringUTFChars(d, nullptr); g_name = s; env->ReleaseStringUTFChars(d, s);
}
extern "C" JNIEXPORT void JNICALL Java_com_viron_warehouser_WarehouserActivity_nativePicked(JNIEnv* env, jclass, jbyteArray a, jstring nm) {
    jsize n = env->GetArrayLength(a); Bytes b((size_t)n);
    env->GetByteArrayRegion(a, 0, n, (jbyte*)b.data());
    const char* s = env->GetStringUTFChars(nm, nullptr); std::string name = s; env->ReleaseStringUTFChars(nm, s);
    PlatPushPicked(b, name);
}
#endif
