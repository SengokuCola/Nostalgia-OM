/* A new client identity per radio session. Nothing is stored on the card. */
#define OPENSSL_API_COMPAT 0x10101000L
#include <openssl/ssl.h>
#include <openssl/ec.h>

int ad_init_client_identity(SSL_CTX *ctx) {
    EC_KEY *ec = EC_KEY_new_by_curve_name(NID_X9_62_prime256v1);
    EVP_PKEY *key = EVP_PKEY_new();
    X509 *cert = X509_new();
    X509_NAME *name = cert ? X509_get_subject_name(cert) : NULL;
    int ok = ctx && ec && key && name &&
        EC_KEY_generate_key(ec) && EVP_PKEY_set1_EC_KEY(key, ec) &&
        X509_set_version(cert, 2) &&
        ASN1_INTEGER_set(X509_get_serialNumber(cert), 1) &&
        X509_gmtime_adj(X509_getm_notBefore(cert), -86400L) &&
        X509_gmtime_adj(X509_getm_notAfter(cert), 365L*86400) &&
        X509_set_pubkey(cert, key) &&
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
                                   (const unsigned char *)"OM-3", -1, -1, 0) &&
        X509_set_issuer_name(cert, name) && X509_sign(cert, key, EVP_sha256()) > 0 &&
        SSL_CTX_use_certificate(ctx, cert) == 1 &&
        SSL_CTX_use_PrivateKey(ctx, key) == 1 && SSL_CTX_check_private_key(ctx) == 1;
    X509_free(cert);
    EVP_PKEY_free(key);
    EC_KEY_free(ec);
    return ok;
}
