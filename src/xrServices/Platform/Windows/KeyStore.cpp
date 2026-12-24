// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "xrServices/KeyStore.h"

#include <algorithm>

#include <windows.h>
#include <ncrypt.h>
#include <wincred.h>

#pragma comment(lib, "ncrypt.lib")
#pragma comment(lib, "advapi32.lib")

static_assert(sizeof(NCRYPT_KEY_HANDLE) == sizeof(u64));

namespace
{
// The names are the game's own, of Latin letters.
std::wstring wide(const std::string_view name) { return std::wstring(name.begin(), name.end()); }
}

std::string KeyStore::Read(const pcstr name)
{
    PCREDENTIALW credential{};
    if (!CredReadW(wide(name).c_str(), CRED_TYPE_GENERIC, 0, &credential))
        return {};
    std::string secret(reinterpret_cast<const char*>(credential->CredentialBlob), credential->CredentialBlobSize);
    CredFree(credential);
    return secret;
}

bool KeyStore::Keep(const pcstr name, const std::string_view secret)
{
    std::wstring target = wide(name), user = L"Dead Air Refined";
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = target.data();
    credential.UserName = user.data();
    credential.CredentialBlobSize = static_cast<ULONG>(secret.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(secret.data()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    return CredWriteW(&credential, 0) != FALSE;
}

void KeyStore::Forget(const pcstr name) { CredDeleteW(wide(name).c_str(), CRED_TYPE_GENERIC, 0); }

KeyStore::SigningKey::~SigningKey()
{
    if (m_key)
        NCryptFreeObject(m_key);
}

KeyStore::SigningKey::Opened KeyStore::SigningKey::Open(const pcstr name)
{
    NCRYPT_PROV_HANDLE provider{};
    if (NCryptOpenStorageProvider(&provider, MS_KEY_STORAGE_PROVIDER, 0) != ERROR_SUCCESS)
        return Opened::NoStore;
    const std::wstring stored = wide(name);
    NCRYPT_KEY_HANDLE key{};
    SECURITY_STATUS status = NCryptOpenKey(provider, &key, stored.c_str(), 0, 0);
    if (status != ERROR_SUCCESS)
    {
        status = NCryptCreatePersistedKey(provider, &key, NCRYPT_ECDSA_P256_ALGORITHM, stored.c_str(), 0, 0);
        if (status == ERROR_SUCCESS)
            status = NCryptFinalizeKey(key, 0);
    }
    NCryptFreeObject(provider);
    m_key = key;
    return status == ERROR_SUCCESS ? Opened::Yes : Opened::NoKey;
}

bool KeyStore::SigningKey::Public(const std::span<u8, 64> point) const
{
    struct
    {
        BCRYPT_ECCKEY_BLOB header;
        u8 point[64];
    } blob{};
    ULONG size = 0;
    if (NCryptExportKey(m_key, 0, BCRYPT_ECCPUBLIC_BLOB, nullptr, reinterpret_cast<PBYTE>(&blob), sizeof(blob), &size, 0) !=
            ERROR_SUCCESS ||
        size != sizeof(blob) || blob.header.cbKey != 32)
        return false;
    std::ranges::copy(blob.point, point.begin());
    return true;
}

bool KeyStore::SigningKey::Sign(const std::span<const u8, 32> digest, const std::span<u8, 64> signature) const
{
    ULONG size = 0;
    return NCryptSignHash(m_key, nullptr, const_cast<PBYTE>(digest.data()), static_cast<ULONG>(digest.size()), signature.data(),
               static_cast<ULONG>(signature.size()), &size, 0) == ERROR_SUCCESS &&
        size == signature.size();
}
