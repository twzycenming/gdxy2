#pragma once
#include "windows.h"
#define BCRYPT_AES_ALGORITHM "AES"
#define BCRYPT_CHAIN_MODE_GCM "ChainingModeGCM"
#define BCRYPT_SHA256_ALGORITHM "SHA256"
#ifdef __cplusplus
extern "C" {
#endif
NTSTATUS BCryptOpenAlgorithmProvider(void**, const char*, const char*, unsigned long);
NTSTATUS BCryptCloseAlgorithmProvider(void*, unsigned long);
NTSTATUS BCryptSetProperty(void*, const char*, unsigned char*, unsigned long, unsigned long);
NTSTATUS BCryptGenerateSymmetricKey(void*, void**, unsigned char*, unsigned long, unsigned char*, unsigned long, unsigned long);
NTSTATUS BCryptDestroyKey(void*);
NTSTATUS BCryptDecrypt(void*, unsigned char*, unsigned long, void*, unsigned char*, unsigned long, unsigned char*, unsigned long, unsigned long*, unsigned long);
NTSTATUS BCryptEncrypt(void*, unsigned char*, unsigned long, void*, unsigned char*, unsigned long, unsigned char*, unsigned long, unsigned long*, unsigned long);
#ifdef __cplusplus
}
#endif