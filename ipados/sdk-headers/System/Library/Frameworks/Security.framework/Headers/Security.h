/* Hand-written stand-in for Security.framework: the base types, random bytes, keychain items, certificates and trust
   (names and values as in Apple's public SDK). */
#ifndef _SECURITY_SECURITY_H_
#define _SECURITY_SECURITY_H_
#include <CoreFoundation/CoreFoundation.h>
#include <stdint.h>
#include <stddef.h>
CF_EXTERN_C_BEGIN
CF_ASSUME_NONNULL_BEGIN
typedef struct CF_BRIDGED_TYPE(id) __SecCertificate *SecCertificateRef;
typedef struct CF_BRIDGED_TYPE(id) __SecIdentity *SecIdentityRef;
typedef struct CF_BRIDGED_TYPE(id) __SecKey *SecKeyRef;
typedef struct CF_BRIDGED_TYPE(id) __SecPolicy *SecPolicyRef;
typedef struct CF_BRIDGED_TYPE(id) __SecAccessControl *SecAccessControlRef;
typedef struct CF_BRIDGED_TYPE(id) __SecTrust *SecTrustRef;
typedef struct __SecRandom *SecRandomRef;
enum {
    errSecSuccess = 0, errSecUnimplemented = -4, errSecParam = -50, errSecAllocate = -108, errSecNotAvailable = -25291,
    errSecAuthFailed = -25293, errSecDuplicateItem = -25299, errSecItemNotFound = -25300, errSecInteractionNotAllowed = -25308,
    errSecDecode = -26275, errSecMissingEntitlement = -34018
};
extern const SecRandomRef kSecRandomDefault;
int SecRandomCopyBytes(SecRandomRef _Nullable rnd, size_t count, void *bytes) __attribute__((warn_unused_result));
CFStringRef _Nullable SecCopyErrorMessageString(OSStatus status, void * _Nullable reserved);

extern const CFStringRef kSecClass, kSecClassGenericPassword, kSecClassInternetPassword, kSecClassCertificate, kSecClassKey,
    kSecClassIdentity, kSecAttrAccessible, kSecAttrAccessibleAfterFirstUnlock, kSecAttrAccessibleAlways,
    kSecAttrAccessibleWhenUnlocked, kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly, kSecAttrAccessGroup, kSecAttrAccount,
    kSecAttrService, kSecAttrLabel, kSecAttrServer, kSecAttrSynchronizable, kSecAttrKeyType, kSecAttrKeyTypeRSA,
    kSecAttrKeyTypeECSECPrimeRandom, kSecAttrKeySizeInBits, kSecAttrIsPermanent, kSecAttrApplicationTag, kSecAttrKeyClass,
    kSecAttrKeyClassPublic, kSecAttrKeyClassPrivate, kSecMatchLimit, kSecMatchLimitOne, kSecMatchLimitAll, kSecReturnData,
    kSecReturnAttributes, kSecReturnRef, kSecReturnPersistentRef, kSecValueData, kSecValueRef, kSecValuePersistentRef,
    kSecUseDataProtectionKeychain, kSecPrivateKeyAttrs, kSecPublicKeyAttrs;
OSStatus SecItemCopyMatching(CFDictionaryRef query, CFTypeRef * _Nullable CF_RETURNS_RETAINED result);
OSStatus SecItemAdd(CFDictionaryRef attributes, CFTypeRef * _Nullable CF_RETURNS_RETAINED result);
OSStatus SecItemUpdate(CFDictionaryRef query, CFDictionaryRef attributesToUpdate);
OSStatus SecItemDelete(CFDictionaryRef query);

CFTypeID SecCertificateGetTypeID(void);
SecCertificateRef _Nullable SecCertificateCreateWithData(CFAllocatorRef _Nullable allocator, CFDataRef data);
CFDataRef SecCertificateCopyData(SecCertificateRef certificate);
CFStringRef _Nullable SecCertificateCopySubjectSummary(SecCertificateRef certificate);
SecKeyRef _Nullable SecCertificateCopyKey(SecCertificateRef certificate);
SecPolicyRef SecPolicyCreateBasicX509(void);
SecPolicyRef SecPolicyCreateSSL(Boolean server, CFStringRef _Nullable hostname);
CFTypeID SecTrustGetTypeID(void);
OSStatus SecTrustCreateWithCertificates(CFTypeRef certificates, CFTypeRef _Nullable policies, SecTrustRef * _Nonnull CF_RETURNS_RETAINED trust);
bool SecTrustEvaluateWithError(SecTrustRef trust, CFErrorRef _Nullable * _Nullable CF_RETURNS_RETAINED error);
OSStatus SecTrustSetAnchorCertificates(SecTrustRef trust, CFArrayRef anchorCertificates);
CFIndex SecTrustGetCertificateCount(SecTrustRef trust);
CFArrayRef _Nullable SecTrustCopyCertificateChain(SecTrustRef trust);
SecKeyRef _Nullable SecTrustCopyKey(SecTrustRef trust);
OSStatus SecIdentityCopyCertificate(SecIdentityRef identityRef, SecCertificateRef * _Nonnull CF_RETURNS_RETAINED certificateRef);
OSStatus SecIdentityCopyPrivateKey(SecIdentityRef identityRef, SecKeyRef * _Nonnull CF_RETURNS_RETAINED privateKeyRef);

typedef CFStringRef SecKeyAlgorithm CF_STRING_ENUM;
extern const SecKeyAlgorithm kSecKeyAlgorithmECDSASignatureMessageX962SHA256, kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256,
    kSecKeyAlgorithmECDHKeyExchangeStandard;
SecKeyRef _Nullable SecKeyCreateRandomKey(CFDictionaryRef parameters, CFErrorRef _Nullable * _Nullable error);
SecKeyRef _Nullable SecKeyCreateWithData(CFDataRef keyData, CFDictionaryRef attributes, CFErrorRef _Nullable * _Nullable error);
SecKeyRef _Nullable SecKeyCopyPublicKey(SecKeyRef key);
CFDataRef _Nullable SecKeyCopyExternalRepresentation(SecKeyRef key, CFErrorRef _Nullable * _Nullable error);
CFDataRef _Nullable SecKeyCreateSignature(SecKeyRef key, SecKeyAlgorithm algorithm, CFDataRef dataToSign, CFErrorRef _Nullable * _Nullable error);
Boolean SecKeyVerifySignature(SecKeyRef key, SecKeyAlgorithm algorithm, CFDataRef signedData, CFDataRef signature, CFErrorRef _Nullable * _Nullable error);
CF_ASSUME_NONNULL_END
CF_EXTERN_C_END
#endif
