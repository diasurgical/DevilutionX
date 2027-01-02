#include "platform/android/android.hpp"

#include "init.hpp"
#include "mpq/mpq_reader.hpp"

#ifdef USE_SDL3
#include <SDL3/SDL_system.h>
#else
#include <SDL.h>
#endif
#include <jni.h>

namespace devilution {
namespace {

bool AreExtraFontsOutOfDateForMpqPath(const char *mpqPath)
{
	std::expected<MpqArchive, std::string> archive = MpqArchive::Open(mpqPath);
	return archive.has_value() && AreExtraFontsOutOfDate(*archive);
}

} // namespace

void QuitAndroidApp()
{
#ifdef USE_SDL3
	JNIEnv *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
	jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
#else
	JNIEnv *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
	jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
#endif
	jclass clazz = env->GetObjectClass(activity);
	jmethodID quit = env->GetMethodID(clazz, "quit", "()V");
	env->CallVoidMethod(activity, quit);
}

} // namespace devilution

extern "C" {
JNIEXPORT jboolean JNICALL Java_org_diasurgical_devilutionx_DevilutionXSDLActivity_areFontsOutOfDate(JNIEnv *env, jclass cls, jstring fonts_mpq)
{
	const char *mpqPath = env->GetStringUTFChars(fonts_mpq, nullptr);
	bool outOfDate = devilution::AreExtraFontsOutOfDateForMpqPath(mpqPath);
	env->ReleaseStringUTFChars(fonts_mpq, mpqPath);
	return outOfDate;
}
}
