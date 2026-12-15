/*
    TlsRoots - root certificates of the system for TLS pools.
    Part of fdcx-miner (GPL-3.0), Copyright (c) 2026 FearDC Team.
*/

#include "TlsRoots.h"

#include <openssl/bio.h>
#include <openssl/pem.h>
#include <openssl/x509.h>

#if defined(_WIN32)
#include <windows.h>
#include <wincrypt.h>
#elif defined(__APPLE__)
#include <Security/Security.h>
#else
#include <unistd.h>
#endif

namespace fdcxtls
{
#if defined(_WIN32) || defined(__APPLE__)
namespace
{
// One DER certificate into the store, a copy that is there already counts too (system stores of
// Windows and macOS give DER, Linux bundles are PEM)
bool addDer(X509_STORE* store, const unsigned char* der, long len)
{
    X509* cert = d2i_X509(nullptr, &der, len);
    if (!cert)
        return false;
    bool added = X509_STORE_add_cert(store, cert) == 1;
    X509_free(cert);
    return added;
}
}  // namespace
#endif

int loadSystemRoots(SSL_CTX* ctx)
{
    X509_STORE* store = SSL_CTX_get_cert_store(ctx);
    int count = 0;

    // SSL_CERT_FILE / SSL_CERT_DIR of the user come first
    SSL_CTX_set_default_verify_paths(ctx);

#if defined(_WIN32)
    HCERTSTORE sys = CertOpenSystemStoreW(0, L"ROOT");
    if (sys)
    {
        PCCERT_CONTEXT cert = nullptr;
        while ((cert = CertEnumCertificatesInStore(sys, cert)) != nullptr)
            if (addDer(store, cert->pbCertEncoded, (long)cert->cbCertEncoded))
                count++;
        CertCloseStore(sys, 0);
    }
#elif defined(__APPLE__)
    CFArrayRef anchors = nullptr;
    if (SecTrustCopyAnchorCertificates(&anchors) == errSecSuccess && anchors)
    {
        for (CFIndex i = 0; i < CFArrayGetCount(anchors); i++)
        {
            SecCertificateRef cert = (SecCertificateRef)CFArrayGetValueAtIndex(anchors, i);
            CFDataRef data = SecCertificateCopyData(cert);
            if (!data)
                continue;
            if (addDer(store, CFDataGetBytePtr(data), (long)CFDataGetLength(data)))
                count++;
            CFRelease(data);
        }
        CFRelease(anchors);
    }
#else
    // the bundle files of the distributions, the first one there holds all roots
    static const char* const bundles[] = {
        "/etc/ssl/certs/ca-certificates.crt",                 // Debian, Ubuntu, Mint, Arch, Gentoo
        "/etc/pki/ca-trust/extracted/pem/tls-ca-bundle.pem",  // Fedora, RHEL
        "/etc/pki/tls/certs/ca-bundle.crt",                   // older Fedora, RHEL, CentOS
        "/etc/ssl/ca-bundle.pem",                             // openSUSE
        "/etc/ssl/cert.pem",                                  // Alpine
    };
    for (const char* bundle : bundles)
    {
        if (access(bundle, R_OK) != 0)
            continue;
        STACK_OF(X509_INFO)* infos = nullptr;
        if (BIO* bio = BIO_new_file(bundle, "r"))
        {
            infos = PEM_X509_INFO_read_bio(bio, nullptr, nullptr, nullptr);
            BIO_free(bio);
        }
        if (!infos)
            continue;
        for (int i = 0; i < sk_X509_INFO_num(infos); i++)
        {
            X509_INFO* info = sk_X509_INFO_value(infos, i);
            if (info->x509 && X509_STORE_add_cert(store, info->x509) == 1)
                count++;
        }
        sk_X509_INFO_pop_free(infos, X509_INFO_free);
        if (count)
            break;
    }
#endif
    return count;
}
}  // namespace fdcxtls
