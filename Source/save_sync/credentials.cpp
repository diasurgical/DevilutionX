#include "save_sync/credentials.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <wincred.h>
#elif defined(__ANDROID__) && !defined(TERMUX)
#include <jni.h>
#ifdef USE_SDL3
#include <SDL3/SDL_system.h>
#else
#include <SDL_system.h>
#endif
#endif

namespace devilution::save_sync {
namespace {

#if defined(__ANDROID__) && !defined(TERMUX)
struct AndroidActivity {
#ifdef USE_SDL3
	JNIEnv *env = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
	jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
#else
	JNIEnv *env = static_cast<JNIEnv *>(SDL_AndroidGetJNIEnv());
	jobject activity = static_cast<jobject>(SDL_AndroidGetActivity());
#endif
	jclass type = env != nullptr && activity != nullptr ? env->GetObjectClass(activity) : nullptr;

	~AndroidActivity()
	{
		if (env == nullptr)
			return;
		if (env->ExceptionCheck())
			env->ExceptionClear();
		if (type != nullptr)
			env->DeleteLocalRef(type);
		if (activity != nullptr)
			env->DeleteLocalRef(activity);
	}
};
#endif

} // namespace

std::optional<std::string> LoadSecret(const std::string &id)
{
#if defined(_WIN32)
	const std::string target = "DevilutionX/SFTP/" + id;
	PCREDENTIALA credential = nullptr;
	if (!CredReadA(target.c_str(), CRED_TYPE_GENERIC, 0, &credential))
		return std::nullopt;
	std::string secret;
	if (credential->CredentialBlobSize != 0)
		secret.assign(reinterpret_cast<const char *>(credential->CredentialBlob), credential->CredentialBlobSize);
	if (credential->CredentialBlobSize != 0)
		SecureZeroMemory(credential->CredentialBlob, credential->CredentialBlobSize);
	CredFree(credential);
	return secret;
#elif defined(__ANDROID__) && !defined(TERMUX)
	AndroidActivity a;
	if (a.type == nullptr)
		return std::nullopt;
	const auto method = a.env->GetMethodID(a.type, "loadSaveSyncSecret", "(Ljava/lang/String;)[B");
	if (method == nullptr)
		return std::nullopt;
	const auto key = a.env->NewStringUTF(id.c_str());
	if (key == nullptr)
		return std::nullopt;
	const auto bytes = static_cast<jbyteArray>(a.env->CallObjectMethod(a.activity, method, key));
	a.env->DeleteLocalRef(key);
	if (a.env->ExceptionCheck() || bytes == nullptr)
		return std::nullopt;
	std::string secret(static_cast<size_t>(a.env->GetArrayLength(bytes)), '\0');
	a.env->GetByteArrayRegion(bytes, 0, static_cast<jsize>(secret.size()), reinterpret_cast<jbyte *>(secret.data()));
	a.env->DeleteLocalRef(bytes);
	if (a.env->ExceptionCheck())
		return std::nullopt;
	return secret;
#else
	return std::nullopt;
#endif
}

bool StoreSecret(const std::string &id, std::string_view secret)
{
#if defined(_WIN32)
	const std::string target = "DevilutionX/SFTP/" + id;
	if (secret.empty())
		return CredDeleteA(target.c_str(), CRED_TYPE_GENERIC, 0) || GetLastError() == ERROR_NOT_FOUND;
	if (secret.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE)
		return false;
	CREDENTIALA credential {};
	credential.Type = CRED_TYPE_GENERIC;
	credential.TargetName = const_cast<char *>(target.c_str());
	credential.CredentialBlobSize = static_cast<DWORD>(secret.size());
	credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char *>(secret.data()));
	credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
	return CredWriteA(&credential, 0) != FALSE;
#elif defined(__ANDROID__) && !defined(TERMUX)
	AndroidActivity a;
	if (a.type == nullptr)
		return false;
	const auto method = a.env->GetMethodID(a.type, "storeSaveSyncSecret", "(Ljava/lang/String;[B)Z");
	if (method == nullptr)
		return false;
	const auto key = a.env->NewStringUTF(id.c_str());
	if (key == nullptr)
		return false;
	const auto bytes = a.env->NewByteArray(static_cast<jsize>(secret.size()));
	if (bytes == nullptr) {
		a.env->DeleteLocalRef(key);
		return false;
	}
	a.env->SetByteArrayRegion(bytes, 0, static_cast<jsize>(secret.size()), reinterpret_cast<const jbyte *>(secret.data()));
	const bool success = !a.env->ExceptionCheck() && a.env->CallBooleanMethod(a.activity, method, key, bytes);
	a.env->DeleteLocalRef(bytes);
	a.env->DeleteLocalRef(key);
	return success && !a.env->ExceptionCheck();
#else
	return false;
#endif
}

void SetSecretInput(bool enabled)
{
#if defined(__ANDROID__) && !defined(TERMUX)
	AndroidActivity a;
	if (a.type != nullptr) {
		const auto method = a.env->GetMethodID(a.type, "setSaveSyncPasswordInput", "(Z)V");
		if (method != nullptr)
			a.env->CallVoidMethod(a.activity, method, static_cast<jboolean>(enabled));
	}
#else
	(void)enabled;
#endif
}

} // namespace devilution::save_sync
